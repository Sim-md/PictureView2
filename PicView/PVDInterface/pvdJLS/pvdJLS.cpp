#include <windows.h>
#include "PictureViewPlugin.h"

#include <charls/charls.h>
#include <memory>
#include <vector>

namespace {
struct JpegLsImage {
    charls::frame_info frame;
    std::vector<BYTE> source;
};

constexpr size_t maxPixels = 64ull * 1024 * 1024;
constexpr size_t maxSourceBytes = 256ull * 1024 * 1024;
constexpr DWORD decodeError = 0x80001001;
constexpr DWORD unsupportedImage = 0x80001002;
}

UINT32 __stdcall pvdInit2(pvdInitPlugin2* init)
{
    if (!init || init->cbSize < sizeof(*init) || init->nMaxVersion < PVD_UNICODE_INTERFACE_VERSION)
        return 0;
    init->nErrNumber = 0;
    init->pContext = nullptr;
    return PVD_UNICODE_INTERFACE_VERSION;
}

void __stdcall pvdExit2(void*) {}

void __stdcall pvdPluginInfo2(pvdInfoPlugin2* info)
{
    if (!info || info->cbSize < sizeof(*info))
        return;
    info->pName = L"JPEG-LS";
    info->pVersion = L"0.1";
    info->pComments = L"JPEG-LS decoder using CharLS 2.4.5";
    info->Flags = PVD_IP_DECODE;
    info->Priority = 0x1000;
}

void __stdcall pvdGetFormats2(void*, pvdFormats2* formats)
{
    if (formats && formats->cbSize >= sizeof(*formats))
        formats->pActive = L"JLS";
}

BOOL __stdcall pvdFileOpen2(void*, const wchar_t*, INT64 fileSize, const BYTE* buffer, UINT32 size, pvdInfoImage2* info)
{
    if (!info || info->cbSize < sizeof(*info))
        return FALSE;
    info->pImageContext = nullptr;
    info->nErrNumber = 0;
    if (!buffer || size < 4 || fileSize != size || buffer[0] != 0xff || buffer[1] != 0xd8)
        return FALSE;
    if (size > maxSourceBytes) {
        info->nErrNumber = unsupportedImage;
        return FALSE;
    }
    try {
        const charls::jpegls_decoder decoder{buffer, size};
        const auto frame = decoder.frame_info();
        if ((frame.component_count != 1 && frame.component_count != 3) ||
            frame.bits_per_sample < 2 || frame.bits_per_sample > 16 ||
            static_cast<size_t>(frame.width) * frame.height > maxPixels) {
            info->nErrNumber = unsupportedImage;
            return FALSE;
        }
        auto image = std::make_unique<JpegLsImage>();
        image->frame = frame;
        image->source.assign(buffer, buffer + size);
        info->nPages = 1;
        info->Flags = 0;
        info->pFormatName = L"JPEG-LS";
        info->pCompression = nullptr;
        info->pComments = nullptr;
        info->pImageContext = image.release();
        return TRUE;
    } catch (const std::bad_alloc&) {
        info->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
    } catch (const charls::jpegls_error&) {
        // Other JPEG variants share the SOI marker. Let the host try other decoders.
    }
    return FALSE;
}

BOOL __stdcall pvdPageInfo2(void*, void* context, pvdInfoPage2* page)
{
    if (!context || !page || page->cbSize < sizeof(*page) || page->iPage)
        return FALSE;
    const auto& frame = static_cast<JpegLsImage*>(context)->frame;
    page->lWidth = frame.width;
    page->lHeight = frame.height;
    page->nBPP = 32;
    page->nErrNumber = 0;
    return TRUE;
}

BOOL __stdcall pvdPageDecode2(void*, void* context, pvdInfoDecode2* page, pvdDecodeCallback2, void*)
{
    if (!context || !page || page->cbSize < sizeof(*page) || page->iPage)
        return FALSE;
    page->nErrNumber = 0;
    page->pImage = nullptr;
    try {
        const auto& image = *static_cast<JpegLsImage*>(context);
        const auto& frame = image.frame;
        const size_t pixelCount = static_cast<size_t>(frame.width) * frame.height;
        const bool wide = frame.bits_per_sample > 8;
        const size_t bytesPerSample = wide ? 2 : 1;
        const charls::jpegls_decoder decoder{image.source, true};
        if (decoder.destination_size() != pixelCount * frame.component_count * bytesPerSample) {
            page->nErrNumber = decodeError;
            return FALSE;
        }
        const auto samples = decoder.decode<std::vector<BYTE>>();
        const bool planar = decoder.interleave_mode() == charls::interleave_mode::none;
        const UINT32 maxSample = (1u << frame.bits_per_sample) - 1;
        auto readSample = [&](size_t pixel, size_t component) {
            const size_t index = planar ? component * pixelCount + pixel : pixel * frame.component_count + component;
            const UINT32 sample = wide
                ? (samples[index * 2] | (static_cast<UINT32>(samples[index * 2 + 1]) << 8))
                : samples[index];
            return static_cast<BYTE>((sample * 255 + maxSample / 2) / maxSample);
        };
        auto pixels = std::make_unique<BYTE[]>(pixelCount * 4);
        for (size_t pixel = 0; pixel < pixelCount; ++pixel) {
            const BYTE red = readSample(pixel, 0);
            pixels[pixel * 4] = frame.component_count == 1 ? red : readSample(pixel, 2);
            pixels[pixel * 4 + 1] = frame.component_count == 1 ? red : readSample(pixel, 1);
            pixels[pixel * 4 + 2] = red;
            pixels[pixel * 4 + 3] = 255;
        }
        page->lWidth = page->lSrcWidth = frame.width;
        page->lHeight = page->lSrcHeight = frame.height;
        page->nBPP = 32;
        page->lImagePitch = static_cast<INT32>(frame.width * 4);
        page->Flags = 0;
        page->ColorModel = PVD_CM_BGR;
        page->pImage = pixels.release();
        return TRUE;
    } catch (const std::bad_alloc&) {
        page->nErrNumber = ERROR_NOT_ENOUGH_MEMORY;
    } catch (const charls::jpegls_error&) {
        page->nErrNumber = decodeError;
    }
    return FALSE;
}

void __stdcall pvdPageFree2(void*, void*, pvdInfoDecode2* page)
{
    delete[] page->pImage;
    page->pImage = nullptr;
}

void __stdcall pvdFileClose2(void*, void* context)
{
    delete static_cast<JpegLsImage*>(context);
}

BOOL __stdcall pvdTranslateError2(DWORD error, wchar_t* buffer, int capacity)
{
    const wchar_t* message = nullptr;
    switch (error) {
    case decodeError: message = L"Could not decode JPEG-LS image"; break;
    case unsupportedImage: message = L"JPEG-LS image exceeds supported dimensions, size, or component count"; break;
    case ERROR_NOT_ENOUGH_MEMORY: message = L"Not enough memory to decode JPEG-LS"; break;
    }
    if (!message || !buffer || capacity <= 0)
        return FALSE;
    lstrcpynW(buffer, message, capacity);
    return TRUE;
}
