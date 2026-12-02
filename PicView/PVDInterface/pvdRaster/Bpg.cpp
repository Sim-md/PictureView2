#include "Raster.h"

extern "C" {
#include <libbpg.h>
}
#include <cstring>

namespace raster {
const wchar_t Name[] = L"BPG";
const wchar_t Extensions[] = L"BPG";
const wchar_t Description[] = L"libbpg decoder for still images";

class BpgImage final : public Image {
public:
    uint32_t Duration(uint32_t) const override { return 0; }

    bool Decode(uint32_t, uint8_t* bgra, uint32_t, uint32_t) override
    {
        std::unique_ptr<BPGDecoderContext, decltype(&bpg_decoder_close)> decoder{
            bpg_decoder_open(), bpg_decoder_close};
        if (!decoder || bpg_decoder_decode(decoder.get(), source.data(), static_cast<int>(source.size())) < 0 ||
            bpg_decoder_start(decoder.get(), BPG_OUTPUT_FORMAT_RGBA32) < 0)
            return false;
        const auto stride = size_t{width} * 4;
        for (uint32_t row = 0; row < height; ++row) {
            if (bpg_decoder_get_line(decoder.get(), bgra + stride * row) < 0)
                return false;
        }
        SwapRedBlue(bgra, size_t{width} * height);
        return true;
    }

    std::vector<uint8_t> source;
};

bool Recognizes(const wchar_t*, const uint8_t* data, size_t size)
{
    return size >= 4 && !std::memcmp(data, "BPG\xFB", 4);
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    BPGImageInfo info{};
    if (bpg_decoder_get_info_from_buf(&info, nullptr, bytes.data(), static_cast<int>(bytes.size())) < 0 ||
        info.has_animation || !ValidDimensions(info.width, info.height))
        return {};
    auto image = std::make_unique<BpgImage>();
    image->width = info.width;
    image->height = info.height;
    image->pages = 1;
    image->alpha = info.has_alpha != 0;
    image->source = std::move(bytes);
    return image;
}
}
