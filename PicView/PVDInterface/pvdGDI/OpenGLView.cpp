#include "OpenGLView.h"

#include <cstdio>

namespace {
constexpr wchar_t className[] = L"PictureView2OpenGLSurface";
constexpr GLenum bgra = 0x80e1;
constexpr GLenum clampToEdge = 0x812f;

class CurrentContext {
public:
    CurrentContext(HDC dc, HGLRC context)
        : previous_(wglGetCurrentContext()), previousDC_(wglGetCurrentDC()),
          current_(wglMakeCurrent(dc, context) != FALSE) {}

    ~CurrentContext()
    {
        if (current_)
            wglMakeCurrent(previousDC_, previous_);
    }

    explicit operator bool() const { return current_; }

private:
    HGLRC previous_;
    HDC previousDC_;
    bool current_;
};
}

LRESULT CALLBACK OpenGLView::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NCDESTROY) {
        if (auto view = reinterpret_cast<OpenGLView*>(GetWindowLongPtrW(window, GWLP_USERDATA))) {
            view->ReleaseContext();
            view->window_ = nullptr;
        }
    } else if (message == WM_ERASEBKGND) {
        return 1;
    } else if (message == WM_NCHITTEST) {
        return HTTRANSPARENT;
    } else if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        if (const HWND parent = GetParent(window))
            InvalidateRect(parent, nullptr, FALSE);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void OpenGLView::ReleaseContext()
{
    if (context_) {
        if (wglGetCurrentContext() == context_)
            wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context_);
        context_ = nullptr;
    }
    if (dc_) {
        ReleaseDC(window_, dc_);
        dc_ = nullptr;
    }
    texture_ = 0;
    uploaded_ = 0;
}

void OpenGLView::Hide()
{
    if (window_ && IsWindowVisible(window_))
        ShowWindow(window_, SW_HIDE);
}

void OpenGLView::Close()
{
    if (window_) {
        // The viewer's display thread owns this window. The raw context
        // has no resources shared with other GL windows or renderers.
        if (GetWindowThreadProcessId(window_, nullptr) == GetCurrentThreadId()) {
            DestroyWindow(window_);
        } else {
            DWORD_PTR ignored = 0;
            SendMessageTimeoutW(window_, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 250, &ignored);
            if (window_) {
                // Leave the system window procedure in place if the owner
                // thread is exiting and cannot dispatch the close message.
                SetWindowLongPtrW(window_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DefWindowProcW));
                SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
                ReleaseContext();
                PostMessageW(window_, WM_CLOSE, 0, 0);
                window_ = nullptr;
            }
        }
    }
    if (module_) {
        UnregisterClassW(className, module_);
        module_ = nullptr;
    }
    unavailableParent_ = nullptr;
}

bool OpenGLView::Open(HINSTANCE module, HWND parent, int width, int height)
{
    if (window_ && GetParent(window_) != parent)
        Close();
    if (unavailableParent_ == parent)
        return false;
    if (window_) {
        RECT client{};
        if (GetClientRect(window_, &client) && client.right == width && client.bottom == height)
            return true;
        return SetWindowPos(window_, nullptr, 0, 0, width, height,
                            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS) != FALSE;
    }

    WNDCLASSW cls{};
    cls.style = CS_OWNDC;
    cls.hInstance = module;
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = className;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        unavailableParent_ = parent;
        return false;
    }
    module_ = module;
    window_ = CreateWindowExW(WS_EX_NOPARENTNOTIFY, className, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_DISABLED,
                              0, 0, width, height, parent, nullptr, module, nullptr);
    if (!window_) {
        Close();
        unavailableParent_ = parent;
        return false;
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    if (!SetWindowLongPtrW(window_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WindowProc))) {
        DestroyWindow(window_);
        window_ = nullptr;
        Close();
        unavailableParent_ = parent;
        return false;
    }

    dc_ = GetDC(window_);
    PIXELFORMATDESCRIPTOR attributes{};
    attributes.nSize = sizeof(attributes);
    attributes.nVersion = 1;
    attributes.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    attributes.iPixelType = PFD_TYPE_RGBA;
    attributes.cColorBits = 32;
    const int format = dc_ ? ChoosePixelFormat(dc_, &attributes) : 0;
    PIXELFORMATDESCRIPTOR actual{};
    if (format && DescribePixelFormat(dc_, format, sizeof(actual), &actual) &&
        (actual.dwFlags & (PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER)) == (PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER) &&
        SetPixelFormat(dc_, format, &actual)) {
        context_ = wglCreateContext(dc_);
        if (context_) {
            CurrentContext binding(dc_, context_);
            const auto version = binding ? reinterpret_cast<const char*>(glGetString(GL_VERSION)) : nullptr;
            int major = 0;
            if (version && std::sscanf(version, "%d", &major) == 1 && major >= 2)
                return true;
        }
    }
    Close();
    unavailableParent_ = parent;
    return false;
}

bool OpenGLView::Upload(const Frame& frame, LockBitmap lock, UnlockBitmap unlock)
{
    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    if (maxSize <= 0 || frame.width > static_cast<UINT>(maxSize) || frame.height > static_cast<UINT>(maxSize))
        return false;

    Gdiplus::GpRect rectangle(0, 0, frame.width, frame.height);
    Gdiplus::BitmapData pixels{};
    if (lock(frame.bitmap, &rectangle, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &pixels) != Gdiplus::Ok)
        return false;

    bool success = false;
    const int64_t stride = pixels.Stride;
    if (pixels.Scan0 && stride % 4 == 0 && (stride < 0 ? -stride : stride) >= int64_t{frame.width} * 4) {
        const auto data = static_cast<const BYTE*>(pixels.Scan0);
        if (!texture_)
            glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampToEdge);
        if (stride > 0) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride / 4));
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, frame.width, frame.height, 0, bgra, GL_UNSIGNED_BYTE, data);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        } else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, frame.width, frame.height, 0, bgra, GL_UNSIGNED_BYTE, nullptr);
            for (UINT y = 0; y < frame.height; ++y)
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, frame.width, 1, bgra, GL_UNSIGNED_BYTE, data + stride * y);
        }
        success = texture_ != 0 && glGetError() == GL_NO_ERROR;
    }
    unlock(frame.bitmap, &pixels);
    uploaded_ = success ? frame.id : 0;
    return success;
}

bool OpenGLView::Paint(HINSTANCE module, HWND parent, const Frame& frame, LockBitmap lock, UnlockBitmap unlock)
{
    RECT client{};
    if (!frame.width || !frame.height || !GetClientRect(parent, &client) || client.right <= 0 ||
        client.bottom <= 0 || !Open(module, parent, client.right, client.bottom))
        return false;

    CurrentContext binding(dc_, context_);
    if (!binding || (uploaded_ != frame.id && !Upload(frame, lock, unlock)))
        return false;

    glViewport(0, 0, client.right, client.bottom);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, client.right, client.bottom, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(GetRValue(frame.background) / 255.0f, GetGValue(frame.background) / 255.0f,
                 GetBValue(frame.background) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, texture_);
    const RECT& r = frame.destination;
    glBegin(GL_QUADS);
    glTexCoord2i(0, 0); glVertex2i(r.left, r.top);
    glTexCoord2i(1, 0); glVertex2i(r.right, r.top);
    glTexCoord2i(1, 1); glVertex2i(r.right, r.bottom);
    glTexCoord2i(0, 1); glVertex2i(r.left, r.bottom);
    glEnd();
    if (glGetError() != GL_NO_ERROR || !SwapBuffers(dc_))
        return false;
    if (!IsWindowVisible(window_))
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}
