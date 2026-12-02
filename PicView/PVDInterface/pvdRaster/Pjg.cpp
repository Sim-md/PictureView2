#include "Raster.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <packjpglib.h>

namespace raster {
const wchar_t Name[] = L"PJG";
const wchar_t Extensions[] = L"PJG";
const wchar_t Description[] = L"packJPG restoration followed by Windows JPEG decoding";

namespace {
struct ComScope {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComScope() { if (SUCCEEDED(result)) CoUninitialize(); }
    bool Ready() const { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
};

bool DecodeJpeg(const std::vector<uint8_t>& jpeg, uint32_t& width, uint32_t& height, uint8_t* output)
{
    ComScope com;
    if (!com.Ready())
        return false;
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(jpeg.data()), static_cast<DWORD>(jpeg.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                               decoder.GetAddressOf())) ||
        FAILED(decoder->GetFrame(0, frame.GetAddressOf())))
        return false;
    UINT actualWidth = 0, actualHeight = 0;
    if (FAILED(frame->GetSize(&actualWidth, &actualHeight)) || !ValidDimensions(actualWidth, actualHeight))
        return false;
    if (!output) {
        width = actualWidth;
        height = actualHeight;
        return true;
    }
    if (width != actualWidth || height != actualHeight)
        return false;
    ComPtr<IWICFormatConverter> converted;
    return SUCCEEDED(factory->CreateFormatConverter(converted.GetAddressOf())) &&
        SUCCEEDED(converted->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                        nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(converted->CopyPixels(nullptr, width * 4, width * height * 4, output));
}
}

class PjgImage final : public Image {
public:
    uint32_t Duration(uint32_t) const override { return 0; }

    bool Decode(uint32_t, uint8_t* bgra, uint32_t pageWidth, uint32_t pageHeight) override
    {
        return DecodeJpeg(jpeg, pageWidth, pageHeight, bgra);
    }

    std::vector<uint8_t> jpeg;
};

bool Recognizes(const wchar_t*, const uint8_t* data, size_t size)
{
    return size >= 3 && data[0] == 'J' && data[1] == 'S';
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    unsigned char* restored = nullptr;
    unsigned int size = 0;
    pjglib_init_streams(bytes.data(), 1, static_cast<int>(bytes.size()), nullptr, 1);
    const bool converted = pjglib_convert_stream2mem(&restored, &size, nullptr);
    const std::unique_ptr<uint8_t, decltype(&pjglib_free)> memory{restored, pjglib_free};
    if (!converted || !restored || !size || size > 256 * 1024 * 1024)
        return {};
    auto image = std::make_unique<PjgImage>();
    image->jpeg.assign(restored, restored + size);
    if (!DecodeJpeg(image->jpeg, image->width, image->height, nullptr))
        return {};
    image->pages = 1;
    return image;
}
}
