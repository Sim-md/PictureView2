#include "../PicView/Base64Image.h"
#include "../PicView/PVDInterface/PictureViewPlugin.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

namespace {
bool LoadAndCheck(const std::filesystem::path& path, const char* entry, bool initialize = true) {
    std::fwprintf(stderr, L"Checking %ls\n", path.filename().c_str());
    const DWORD flags = initialize
        ? LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
        : DONT_RESOLVE_DLL_REFERENCES;
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, flags);
    if (!module) {
        std::fwprintf(stderr, L"Could not load %ls (Win32 error %lu)\n", path.c_str(), GetLastError());
        return false;
    }
    const bool found = GetProcAddress(module, entry) != nullptr;
    FreeLibrary(module);
    if (!found) std::fprintf(stderr, "Missing export: %s\n", entry);
    return found;
}

bool CheckWrappedImage(const char* source, const wchar_t* expectedExt) {
    auto image = Base64Image::Open(L"photo.txt", reinterpret_cast<const BYTE*>(source), std::strlen(source));
    if (!image || image->Bytes().size() != 58 || image->Bytes()[54] != 7 ||
        image->Bytes()[55] != 24 || image->Bytes()[56] != 250)
        return false;
    const std::filesystem::path temp(image->Path());
    if (temp.extension() != expectedExt || !std::filesystem::exists(temp))
        return false;
    image.reset();
    return !std::filesystem::exists(temp);
}

bool CheckSvg(const std::filesystem::path& path) {
    const std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> module(
        LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
        FreeLibrary);
    if (!module) return false;
    const auto init = reinterpret_cast<decltype(&pvdInit2)>(GetProcAddress(module.get(), "pvdInit2"));
    const auto exit = reinterpret_cast<decltype(&pvdExit2)>(GetProcAddress(module.get(), "pvdExit2"));
    const auto open = reinterpret_cast<decltype(&pvdFileOpen2)>(GetProcAddress(module.get(), "pvdFileOpen2"));
    const auto close = reinterpret_cast<decltype(&pvdFileClose2)>(GetProcAddress(module.get(), "pvdFileClose2"));
    const auto decode = reinterpret_cast<decltype(&pvdPageDecode2)>(GetProcAddress(module.get(), "pvdPageDecode2"));
    const auto freePage = reinterpret_cast<decltype(&pvdPageFree2)>(GetProcAddress(module.get(), "pvdPageFree2"));
    if (!init || !exit || !open || !close || !decode || !freePage) return false;
    pvdInitPlugin2 settings{};
    settings.cbSize = sizeof(settings);
    settings.nMaxVersion = PVD_UNICODE_INTERFACE_VERSION;
    settings.hModule = module.get();
    if (init(&settings) != PVD_UNICODE_INTERFACE_VERSION) return false;

    const auto check = [&](const wchar_t* filename, std::string_view content, bool shouldDecode) {
        pvdInfoImage2 image{};
        image.cbSize = sizeof(image);
        if (!open(settings.pContext, filename, content.size(),
                  reinterpret_cast<const BYTE*>(content.data()), static_cast<UINT32>(content.size()), &image))
            return !shouldDecode;
        pvdInfoDecode2 frame{};
        frame.cbSize = sizeof(frame);
        const bool ok = shouldDecode && decode(settings.pContext, image.pImageContext, &frame, nullptr, nullptr)
            && image.nPages == 1 && frame.lWidth == 4 && frame.lHeight == 2 && frame.lImagePitch == 16
            && frame.ColorModel == PVD_CM_BGRA && (frame.Flags & PVD_IDF_ALPHA) && frame.pImage
            && frame.pImage[3] == 0
            && frame.pImage[4] == 0 && frame.pImage[5] == 0 && frame.pImage[6] >= 250
            && frame.pImage[7] >= 125 && frame.pImage[7] <= 130
            && frame.pImage[8] == 255 && frame.pImage[9] == 0 && frame.pImage[10] == 0 && frame.pImage[11] == 255;
        if (frame.pImage) freePage(settings.pContext, image.pImageContext, &frame);
        close(settings.pContext, image.pImageContext);
        return ok;
    };

    constexpr auto svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4 2"><path d="M1 0h1v1H1z" fill="red" fill-opacity=".5"/><path d="M2 0h1v1H2z" fill="blue"/></svg>)SVG";
    constexpr auto encoded = "PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCA0IDIiPjxwYXRoIGQ9Ik0xIDBoMXYxSDF6IiBmaWxsPSJyZWQiIGZpbGwtb3BhY2l0eT0iLjUiLz48cGF0aCBkPSJNMiAwaDF2MUgyeiIgZmlsbD0iYmx1ZSIvPjwvc3ZnPg==";
    const auto wrapped = Base64Image::Open(L"image.txt", reinterpret_cast<const BYTE*>(encoded), std::strlen(encoded));
    const std::string dataUrl = std::string("data:image/svg+xml;base64,") + encoded;
    const auto url = Base64Image::Open(L"image.txt", reinterpret_cast<const BYTE*>(dataUrl.data()), dataUrl.size());
    const auto checkWrapped = [&](const auto& source) {
        return source && check(source->Path(), {reinterpret_cast<const char*>(source->Bytes().data()),
                                                source->Bytes().size()}, true);
    };
    const bool ok = check(L"image.svg", svg, true)
        && check(L"image.bin", std::string("\xef\xbb\xbf<?xml version=\"1.0\"?><!-- sample -->\n") + svg, true)
        && checkWrapped(wrapped) && checkWrapped(url)
        && check(L"empty.svg", "<svg", false)
        && check(L"too-large.svg", R"(<svg width="40000" height="40000"/>)", false);
    exit(settings.pContext);
    return ok;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 1;
    const auto package = std::filesystem::absolute(argv[1]);
    if (!LoadAndCheck(package / L"0PictureView.dll", "GetGlobalInfoW") ||
        !LoadAndCheck(package / L"0PictureView.dl_", "OpenFilePluginW") ||
        // The wrapper installs Far-specific hooks from DllMain.
        !LoadAndCheck(package / argv[2], "InitPlugin", false))
        return 2;
    for (const auto* name : {L"GDIPlus.pvd", L"WIC.pvd", L"EBMP.pvd", L"JLS.pvd", L"WebP.pvd",
                             L"Flif.pvd", L"Bpg.pvd", L"DjVu.pvd", L"Pjg.pvd", L"ITP.pvd"}) {
        if (!LoadAndCheck(package / name, "pvdInit2")) return 3;
    }
    if (!CheckWrappedImage("Qk06AAAAAAAAADYAAAAoAAAAAQAAAAEAAAABABgAAAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAABxj6AA==", L".bmp") ||
        !CheckWrappedImage("data:image/png;base64,Qk06AAAAAAAAADYAAAAoAAAAAQAAAAEAAAABABgAAAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAABxj6AA%3D%3D", L".bmp")) {
        std::fputs("Base64 unpacking or temporary-file cleanup failed\n", stderr);
        return 4;
    }
    if (!CheckSvg(package / L"SVG.pvd")) {
        std::fputs("SVG decoding failed\n", stderr);
        return 5;
    }
    std::puts("PictureView, Far3Wrap, eleven decoders and Base64 unpacking verified");
    return 0;
}
