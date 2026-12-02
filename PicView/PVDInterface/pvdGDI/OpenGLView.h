#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <GL/gl.h>
#include <cstdint>

class OpenGLView {
public:
    using LockBitmap = decltype(&Gdiplus::DllExports::GdipBitmapLockBits);
    using UnlockBitmap = decltype(&Gdiplus::DllExports::GdipBitmapUnlockBits);

    struct Frame {
        Gdiplus::GpBitmap* bitmap;
        UINT width;
        UINT height;
        uint64_t id;
        RECT destination;
        COLORREF background;
    };

    ~OpenGLView() { Close(); }
    bool Paint(HINSTANCE module, HWND parent, const Frame& frame, LockBitmap lock, UnlockBitmap unlock);
    void Hide();
    void Close();

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    bool Open(HINSTANCE module, HWND parent, int width, int height);
    void ReleaseContext();
    bool Upload(const Frame& frame, LockBitmap lock, UnlockBitmap unlock);

    HWND window_ = nullptr;
    HWND unavailableParent_ = nullptr;
    HINSTANCE module_ = nullptr;
    HDC dc_ = nullptr;
    HGLRC context_ = nullptr;
    GLuint texture_ = 0;
    uint64_t uploaded_ = 0;
};
