#pragma once

#include <windows.h>

void ShowAnimatedSvg(HINSTANCE module, HWND viewer, const wchar_t* path, const RECT& image, COLORREF background);
void CloseAnimatedSvg(HWND viewer);
