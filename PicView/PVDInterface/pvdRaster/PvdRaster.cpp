#include <windows.h>
#include "../PictureViewPlugin.h"
#include "Raster.h"

#include <algorithm>
#include <new>

namespace {
constexpr UINT32 MaxFileSize = 256 * 1024 * 1024;
constexpr DWORD InvalidImage = 0x80001001;

std::vector<uint8_t> ReadImage(const wchar_t* path, INT64 length, const BYTE* prefix, UINT32 size)
{
    if (length == size)
        return {prefix, prefix + size};
    if (!path || size > length)
        return {};

    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    LARGE_INTEGER actual{};
    DWORD read = 0;
    const bool complete = GetFileSizeEx(file, &actual) && actual.QuadPart == length
        && ReadFile(file, bytes.data(), static_cast<DWORD>(length), &read, nullptr)
        && read == length;
    CloseHandle(file);
    if (!complete || !std::equal(prefix, prefix + size, bytes.begin()))
        return {};
    return bytes;
}
}

UINT32 __stdcall pvdInit2(pvdInitPlugin2* init)
{
    if (!init || init->cbSize < sizeof(*init) || init->nMaxVersion < PVD_UNICODE_INTERFACE_VERSION)
        return 0;
    init->pContext = nullptr;
    init->nErrNumber = 0;
    return PVD_UNICODE_INTERFACE_VERSION;
}

void __stdcall pvdExit2(void*) {}

void __stdcall pvdPluginInfo2(pvdInfoPlugin2* info)
{
    if (!info || info->cbSize < sizeof(*info))
        return;
    info->pName = raster::Name;
    info->pVersion = L"1.0";
    info->pComments = raster::Description;
    info->Flags = PVD_IP_DECODE;
    info->Priority = 0x1000;
}

void __stdcall pvdGetFormats2(void*, pvdFormats2* formats)
{
    if (formats && formats->cbSize >= sizeof(*formats))
        formats->pActive = raster::Extensions;
}

BOOL __stdcall pvdFileOpen2(void*, const wchar_t* path, INT64 length, const BYTE* buffer,
                            UINT32 size, pvdInfoImage2* info)
{
    if (!info || info->cbSize < sizeof(*info))
        return FALSE;
    info->pImageContext = nullptr;
    info->nErrNumber = 0;
    if (!buffer || !raster::Recognizes(path, buffer, size))
        return FALSE;
    if (length <= 0 || length > MaxFileSize) {
        info->nErrNumber = InvalidImage;
        return FALSE;
    }
    try {
        auto bytes = ReadImage(path, length, buffer, size);
        auto image = bytes.empty() ? nullptr : raster::Open(std::move(bytes));
        uint32_t width = 0, height = 0;
        if (!image || !image->pages || !image->PageDimensions(0, width, height) ||
            !raster::ValidDimensions(width, height)) {
            info->nErrNumber = InvalidImage;
            return FALSE;
        }
        info->nPages = image->pages;
        info->Flags = image->Duration(0) ? PVD_IIF_ANIMATED : 0;
        info->pFormatName = raster::Name;
        info->pImageContext = image.release();
        return TRUE;
    } catch (const std::bad_alloc&) {
        info->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
}

BOOL __stdcall pvdPageInfo2(void*, void* context, pvdInfoPage2* page)
{
    const auto image = static_cast<raster::Image*>(context);
    if (!image || !page || page->cbSize < sizeof(*page) || page->iPage >= image->pages)
        return FALSE;
    if (!image->PageDimensions(page->iPage, page->lWidth, page->lHeight) ||
        !raster::ValidDimensions(page->lWidth, page->lHeight))
        return FALSE;
    page->nBPP = 32;
    page->lFrameTime = image->Duration(page->iPage);
    page->nErrNumber = 0;
    return TRUE;
}

BOOL __stdcall pvdPageDecode2(void*, void* context, pvdInfoDecode2* page, pvdDecodeCallback2, void*)
{
    const auto image = static_cast<raster::Image*>(context);
    if (!image || !page || page->cbSize < sizeof(*page) || page->iPage >= image->pages)
        return FALSE;
    page->pImage = nullptr;
    page->nErrNumber = 0;
    try {
        uint32_t width = 0, height = 0;
        if (!image->PageDimensions(page->iPage, width, height) || !raster::ValidDimensions(width, height)) {
            page->nErrNumber = InvalidImage;
            return FALSE;
        }
        auto pixels = std::make_unique_for_overwrite<BYTE[]>(size_t{width} * height * 4);
        if (!image->Decode(page->iPage, pixels.get(), width, height)) {
            page->nErrNumber = InvalidImage;
            return FALSE;
        }
        page->lWidth = page->lSrcWidth = width;
        page->lHeight = page->lSrcHeight = height;
        page->nBPP = 32;
        page->lImagePitch = static_cast<INT32>(width * 4);
        page->Flags = image->alpha ? PVD_IDF_ALPHA : 0;
        page->ColorModel = image->alpha ? PVD_CM_BGRA : PVD_CM_BGR;
        page->pImage = pixels.release();
        return TRUE;
    } catch (const std::bad_alloc&) {
        page->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
}

void __stdcall pvdPageFree2(void*, void*, pvdInfoDecode2* page)
{
    delete[] page->pImage;
    page->pImage = nullptr;
}

void __stdcall pvdFileClose2(void*, void* context)
{
    delete static_cast<raster::Image*>(context);
}

BOOL __stdcall pvdTranslateError2(DWORD error, wchar_t* message, int length)
{
    if (!message || length <= 0 || error != InvalidImage)
        return FALSE;
    lstrcpynW(message, L"Invalid image or image exceeds decoding limits.", length);
    return TRUE;
}
