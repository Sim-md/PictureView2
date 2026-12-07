#include "SvgAnimation.h"

#include <WebView2.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(__MINGW32__)
// The SDK declares these IIDs via MIDL_INTERFACE, which MinGW treats as a plain struct.
__CRT_UUID_DECL(ICoreWebView2Controller2, 0xc979903e, 0xd4ca, 0x4228, 0x92, 0xeb, 0x47, 0xee, 0x3f, 0xa9, 0x6e, 0xab)
__CRT_UUID_DECL(ICoreWebView2Controller3, 0xf9614724, 0x5d2b, 0x41dc, 0xae, 0xf7, 0x73, 0xd6, 0x2b, 0x51, 0x54, 0x3b)
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, 0x4e8a3389, 0xc9d8, 0x4bd2, 0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d)
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, 0x6c4819f3, 0xc9b7, 0x4260, 0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c)
__CRT_UUID_DECL(ICoreWebView2WebResourceRequestedEventHandler, 0xab00b74c, 0x15f1, 0x4646, 0x80, 0xe8, 0xe7, 0x63, 0x41, 0xd2, 0x5d, 0x71)
__CRT_UUID_DECL(ICoreWebView2NavigationCompletedEventHandler, 0xd33a35bf, 0x1c49, 0x4f98, 0x93, 0xab, 0x00, 0x6e, 0x05, 0x33, 0xfe, 0x1c)
__CRT_UUID_DECL(ICoreWebView2ProcessFailedEventHandler, 0x79e0aea4, 0x990b, 0x42d9, 0xaa, 0x1d, 0x0f, 0xcc, 0x2e, 0x5b, 0xc7, 0xf1)
__CRT_UUID_DECL(ICoreWebView2ExecuteScriptCompletedHandler, 0x49511172, 0xcc67, 0x4bca, 0x99, 0x23, 0x13, 0x71, 0x12, 0xf4, 0xc4, 0xcc)
#endif

namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t ViewClass[] = L"PictureView2SvgAnimation";
constexpr wchar_t ViewProperty[] = L"PictureView2SvgAnimationState";
constexpr wchar_t ImageUrl[] = L"https://pictureview-svg.invalid/image.svg";
constexpr wchar_t Page[] = LR"HTML(<!doctype html>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src https://pictureview-svg.invalid; style-src 'unsafe-inline'">
<style>html,body{margin:0;overflow:hidden;background:transparent}img{position:absolute;pointer-events:none}</style>
<img alt="" src="https://pictureview-svg.invalid/image.svg">
)HTML";

template<class Interface, class Function, class... Args>
class Callback final : public Interface {
public:
    explicit Callback(Function function) : function_(std::move(function)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** output) override
    {
        if (!output) return E_POINTER;
        *output = nullptr;
        if (!IsEqualIID(id, IID_IUnknown) && !IsEqualIID(id, __uuidof(Interface)))
            return E_NOINTERFACE;
        *output = static_cast<Interface*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG remaining = --references_;
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override
    {
        try {
            return function_(args...);
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
    }

private:
    std::atomic<ULONG> references_{1};
    Function function_;
};

template<class Interface, class... Args, class Function>
ComPtr<Interface> MakeHandler(Function function)
{
    ComPtr<Interface> result;
    result.Attach(new Callback<Interface, Function, Args...>(std::move(function)));
    return result;
}

using CreateEnvironment = decltype(&CreateCoreWebView2EnvironmentWithOptions);

CreateEnvironment LoadWebView(HINSTANCE module)
{
    // Keep async COM callback code and the official loader valid until Far exits.
    // The viewer windows, controllers and environments are released on close.
    static const auto create = [module]() -> CreateEnvironment {
        std::wstring path(32768, L'\0');
        const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
        if (!length || length >= path.size())
            return nullptr;
        path.resize(length);
        const auto separator = path.find_last_of(L"\\/");
        if (separator == std::wstring::npos)
            return nullptr;
        path.resize(separator + 1);
        path += L"WebView2Loader.dll";
        const auto loader = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!loader)
            return nullptr;
        const auto function = reinterpret_cast<CreateEnvironment>(
            GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));
        HMODULE pinned = nullptr;
        if (!function || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&ShowAnimatedSvg), &pinned)) {
            FreeLibrary(loader);
            return nullptr;
        }
        return function;
    }();
    return create;
}

std::vector<BYTE> ReadAnimatedSvg(const wchar_t* path)
{
    const auto file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    struct FileHandle {
        HANDLE value;
        ~FileHandle() { CloseHandle(value); }
    } handle{file};
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 256 * 1024 * 1024)
        return {};
    std::vector<BYTE> data(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    if (!ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr) || read != data.size())
        return {};
    const std::string_view svg(reinterpret_cast<const char*>(data.data()), data.size());
    const auto containsCss = [&](std::string_view keyword) {
        return std::search(svg.begin(), svg.end(), keyword.begin(), keyword.end(),
            [](char ch, char lower) {
                return (ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch) == lower;
            }) != svg.end();
    };
    if (svg.find("<animate") == svg.npos && svg.find("<set") == svg.npos &&
        !containsCss("@keyframes") && !containsCss("animation"))
        return {};
    return data;
}

std::wstring UserDataFolder()
{
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!length)
        return {};
    std::wstring folder(length, L'\0');
    const auto written = GetEnvironmentVariableW(L"LOCALAPPDATA", folder.data(), length);
    if (!written || written >= length)
        return {};
    folder.resize(written);
    folder += L"\\PictureView2-WebView2";
    return folder;
}

class View : public std::enable_shared_from_this<View> {
public:
    explicit View(const wchar_t* filename) : path(filename) {}

    void Start(HINSTANCE module, HWND viewer)
    {
        image_ = ReadAnimatedSvg(path.c_str());
        if (image_.empty())
            return;
        const auto create = LoadWebView(module);
        if (!create)
            return;
        const auto folder = UserDataFolder();
        if (folder.empty())
            return;
        apartment_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        if (!apartment_)
            return;

        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = module;
        windowClass.lpszClassName = ViewClass;
        if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return;
        window_ = CreateWindowExW(WS_EX_NOPARENTNOTIFY | WS_EX_NOACTIVATE, ViewClass, nullptr,
            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_DISABLED, 0, 0, 1, 1,
            viewer, nullptr, module, nullptr);
        if (!window_)
            return;
        const auto created = MakeHandler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            HRESULT, ICoreWebView2Environment*>([weak = weak_from_this()](HRESULT result, ICoreWebView2Environment* environment) {
            if (const auto view = weak.lock(); view && SUCCEEDED(result) && environment)
                view->CreateController(environment);
            return S_OK;
        });
        create(nullptr, folder.c_str(), nullptr, created.Get());
    }

    ~View()
    {
        if (controller_)
            controller_->Close();
        web_.Reset();
        controller_.Reset();
        environment_.Reset();
        if (window_ && IsWindow(window_))
            DestroyWindow(window_);
        if (apartment_)
            CoUninitialize();
    }

    void Resize(const RECT& image, COLORREF color)
    {
        if (!window_ || !IsWindow(window_))
            return;
        RECT client{}, visible{};
        GetClientRect(GetParent(window_), &client);
        IntersectRect(&visible, &client, &image);
        if (EqualRect(&image, &imageRect_) && EqualRect(&visible, &bounds_) && color == background_)
            return;
        imageRect_ = image;
        bounds_ = visible;
        background_ = color;
        UpdateBounds();
    }

    const std::wstring path;

private:
    void CreateController(ICoreWebView2Environment* environment)
    {
        environment_ = environment;
        const auto created = MakeHandler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            HRESULT, ICoreWebView2Controller*>([weak = weak_from_this()](HRESULT result, ICoreWebView2Controller* controller) {
            if (SUCCEEDED(result) && controller) {
                if (const auto view = weak.lock())
                    view->Configure(controller);
                else
                    controller->Close();
            }
            return S_OK;
        });
        environment->CreateCoreWebView2Controller(window_, created.Get());
    }

    void Configure(ICoreWebView2Controller* controller)
    {
        controller_ = controller;
        controller->put_IsVisible(FALSE);
        if (FAILED(controller->get_CoreWebView2(web_.GetAddressOf())))
            return;
        ComPtr<ICoreWebView2Settings> settings;
        if (FAILED(web_->get_Settings(settings.GetAddressOf())) || FAILED(settings->put_IsScriptEnabled(FALSE)))
            return;
        settings->put_IsWebMessageEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        if (ComPtr<ICoreWebView2Controller3> scaling; SUCCEEDED(controller_.As(&scaling))) {
            scaling->put_ShouldDetectMonitorScaleChanges(FALSE);
            scaling->put_RasterizationScale(1.0);
        }

        const auto resource = MakeHandler<ICoreWebView2WebResourceRequestedEventHandler,
            ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*>(
            [weak = weak_from_this()](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
                if (const auto view = weak.lock())
                    return view->ServeImage(args);
                return E_ABORT;
            });
        EventRegistrationToken token{};
        if (FAILED(web_->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)) ||
            FAILED(web_->add_WebResourceRequested(resource.Get(), &token)))
            return;

        const auto loaded = MakeHandler<ICoreWebView2NavigationCompletedEventHandler,
            ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
            [weak = weak_from_this()](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) {
                BOOL success = FALSE;
                if (const auto view = weak.lock(); view && SUCCEEDED(args->get_IsSuccess(&success)) && success)
                    view->ShowWhenDecoded();
                return S_OK;
            });
        const auto failed = MakeHandler<ICoreWebView2ProcessFailedEventHandler,
            ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>(
            [weak = weak_from_this()](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) {
                if (const auto view = weak.lock()) {
                    view->ready_ = false;
                    ShowWindow(view->window_, SW_HIDE);
                    InvalidateRect(GetParent(view->window_), nullptr, FALSE);
                }
                return S_OK;
            });
        if (FAILED(web_->add_NavigationCompleted(loaded.Get(), &token)) ||
            FAILED(web_->add_ProcessFailed(failed.Get(), &token)))
            return;
        UpdateBounds();
        web_->NavigateToString(Page);
    }

    HRESULT ServeImage(ICoreWebView2WebResourceRequestedEventArgs* args)
    {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        LPWSTR uri = nullptr;
        if (FAILED(args->get_Request(request.GetAddressOf())) || FAILED(request->get_Uri(&uri)))
            return E_FAIL;
        const bool matches = uri && std::wcscmp(uri, ImageUrl) == 0;
        CoTaskMemFree(uri);
        ComPtr<IStream> stream;
        if (matches)
            stream.Attach(SHCreateMemStream(image_.data(), static_cast<UINT>(image_.size())));
        ComPtr<ICoreWebView2WebResourceResponse> response;
        const HRESULT result = environment_->CreateWebResourceResponse(stream.Get(), stream ? 200 : 403,
            stream ? L"OK" : L"Blocked", stream ? L"Content-Type: image/svg+xml\r\nCache-Control: no-store" : L"",
            response.GetAddressOf());
        return SUCCEEDED(result) ? args->put_Response(response.Get()) : result;
    }

    void ShowWhenDecoded()
    {
        const auto finished = MakeHandler<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
            [weak = weak_from_this()](HRESULT result, LPCWSTR value) {
                if (const auto view = weak.lock(); view && SUCCEEDED(result) &&
                    value && std::wcscmp(value, L"true") == 0) {
                    view->ready_ = true;
                    view->UpdateBounds();
                }
                return S_OK;
            });
        web_->ExecuteScript(L"Boolean(document.images[0].naturalWidth)", finished.Get());
    }

    void UpdateBounds()
    {
        if (!controller_)
            return;
        const LONG width = bounds_.right - bounds_.left;
        const LONG height = bounds_.bottom - bounds_.top;
        if (width <= 0 || height <= 0) {
            ShowWindow(window_, SW_HIDE);
            controller_->put_IsVisible(FALSE);
            return;
        }
        SetWindowPos(window_, HWND_TOP, bounds_.left, bounds_.top, width, height, SWP_NOACTIVATE);
        controller_->put_Bounds(RECT{0, 0, width, height});
        controller_->NotifyParentWindowPositionChanged();
        if (ComPtr<ICoreWebView2Controller2> background; SUCCEEDED(controller_.As(&background))) {
            background->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{
                255, GetRValue(background_), GetGValue(background_), GetBValue(background_)});
        }
        if (!ready_)
            return;
        wchar_t layout[200]{};
        swprintf(layout, std::size(layout),
            L"document.images[0].style.cssText='left:%ldpx;top:%ldpx;width:%ldpx;height:%ldpx'",
            imageRect_.left - bounds_.left, imageRect_.top - bounds_.top,
            imageRect_.right - imageRect_.left, imageRect_.bottom - imageRect_.top);
        web_->ExecuteScript(layout, nullptr);
        controller_->put_IsVisible(TRUE);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }

    HWND window_ = nullptr;
    bool apartment_ = false;
    bool ready_ = false;
    COLORREF background_ = 0;
    RECT imageRect_{}, bounds_{};
    std::vector<BYTE> image_;
    ComPtr<ICoreWebView2Environment> environment_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> web_;
};

using ViewOwner = std::shared_ptr<View>;
}

void CloseAnimatedSvg(HWND viewer)
{
    delete reinterpret_cast<ViewOwner*>(RemovePropW(viewer, ViewProperty));
}

void ShowAnimatedSvg(HINSTANCE module, HWND viewer, const wchar_t* path, const RECT& image, COLORREF background)
{
    try {
        auto owner = reinterpret_cast<ViewOwner*>(GetPropW(viewer, ViewProperty));
        if (owner && (!path || (*owner)->path != path)) {
            CloseAnimatedSvg(viewer);
            owner = nullptr;
        }
        if (!path)
            return;
        auto view = owner ? *owner : std::make_shared<View>(path);
        if (!owner) {
            auto newOwner = std::make_unique<ViewOwner>(view);
            if (!SetPropW(viewer, ViewProperty, newOwner.get()))
                return;
            newOwner.release();
            view->Start(module, viewer);
        }
        view->Resize(image, background);
    } catch (const std::bad_alloc&) {
        CloseAnimatedSvg(viewer);
    }
}
