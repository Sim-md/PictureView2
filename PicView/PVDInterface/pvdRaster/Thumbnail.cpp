#include <windows.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "../PictureViewPlugin.h"
#include "Raster.h"

#include <cstring>
#include <new>

namespace {
struct Thumbnail {
    UINT width = 0;
    UINT height = 0;
    bool alpha = false;
    std::vector<BYTE> pixels;
};

struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

bool ReadThumbnail(const wchar_t* path, Thumbnail& image)
{
    const Apartment apartment;
    if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE)
        return false;

    using Microsoft::WRL::ComPtr;
    ComPtr<IShellItem> item;
    ComPtr<IThumbnailCache> cache;
    ComPtr<ISharedBitmap> shared;
    if (FAILED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(item.GetAddressOf()))) ||
        FAILED(CoCreateInstance(__uuidof(LocalThumbnailCache), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(cache.GetAddressOf()))) ||
        FAILED(cache->GetThumbnail(item.Get(), 2048, WTS_EXTRACTDONOTCACHE, shared.GetAddressOf(),
                                   nullptr, nullptr)))
        return false;

    HBITMAP bitmap = nullptr;
    WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
    if (FAILED(shared->GetSharedBitmap(&bitmap)) || !bitmap || FAILED(shared->GetFormat(&alpha)))
        return false;

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> source;
    ComPtr<IWICFormatConverter> converted;
    image.alpha = alpha == WTSAT_ARGB;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateBitmapFromHBITMAP(bitmap, nullptr,
            image.alpha ? WICBitmapUsePremultipliedAlpha : WICBitmapIgnoreAlpha, source.GetAddressOf())) ||
        FAILED(source->GetSize(&image.width, &image.height)) ||
        !raster::ValidDimensions(image.width, image.height) ||
        FAILED(factory->CreateFormatConverter(converted.GetAddressOf())) ||
        FAILED(converted->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)))
        return false;

    image.pixels.resize(size_t{image.width} * image.height * 4);
    return SUCCEEDED(converted->CopyPixels(nullptr, image.width * 4,
                                           static_cast<UINT>(image.pixels.size()), image.pixels.data()));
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
void __stdcall pvdGetFormats2(void*, pvdFormats2*) {}

void __stdcall pvdPluginInfo2(pvdInfoPlugin2* info)
{
    if (!info || info->cbSize < sizeof(*info))
        return;
    info->pName = L"Windows thumbnails";
    info->pVersion = L"1.0";
    info->Flags = PVD_IP_DECODE;
    info->Priority = 0;
}

BOOL __stdcall pvdFileOpen2(void*, const wchar_t* path, INT64, const BYTE*, UINT32, pvdInfoImage2* info)
{
    if (!info || info->cbSize < sizeof(*info) || !path)
        return FALSE;
    info->pImageContext = nullptr;
    info->nErrNumber = 0;
    try {
        auto image = std::make_unique<Thumbnail>();
        if (!ReadThumbnail(path, *image))
            return FALSE;
        info->nPages = 1;
        info->Flags = 0;
        info->pFormatName = L"Windows thumbnail";
        info->pImageContext = image.release();
        return TRUE;
    } catch (const std::bad_alloc&) {
        info->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
}

BOOL __stdcall pvdPageInfo2(void*, void* context, pvdInfoPage2* page)
{
    if (!context || !page || page->cbSize < sizeof(*page) || page->iPage)
        return FALSE;
    const auto& image = *static_cast<Thumbnail*>(context);
    page->lWidth = image.width;
    page->lHeight = image.height;
    page->nBPP = 32;
    page->nErrNumber = 0;
    return TRUE;
}

BOOL __stdcall pvdPageDecode2(void*, void* context, pvdInfoDecode2* page, pvdDecodeCallback2, void*)
{
    if (!context || !page || page->cbSize < sizeof(*page) || page->iPage)
        return FALSE;
    const auto& image = *static_cast<Thumbnail*>(context);
    page->pImage = new (std::nothrow) BYTE[image.pixels.size()];
    if (!page->pImage) {
        page->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
    std::memcpy(page->pImage, image.pixels.data(), image.pixels.size());
    page->lWidth = page->lSrcWidth = image.width;
    page->lHeight = page->lSrcHeight = image.height;
    page->lImagePitch = image.width * 4;
    page->nBPP = 32;
    page->nErrNumber = 0;
    page->Flags = image.alpha ? PVD_IDF_ALPHA : 0;
    page->ColorModel = image.alpha ? PVD_CM_BGRA : PVD_CM_BGR;
    return TRUE;
}

void __stdcall pvdPageFree2(void*, void*, pvdInfoDecode2* page)
{
    delete[] page->pImage;
    page->pImage = nullptr;
}

void __stdcall pvdFileClose2(void*, void* context)
{
    delete static_cast<Thumbnail*>(context);
}

BOOL __stdcall pvdTranslateError2(DWORD, wchar_t*, int) { return FALSE; }
