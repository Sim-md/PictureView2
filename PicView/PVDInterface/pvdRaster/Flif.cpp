#include "Raster.h"

#include <flif_dec.h>
#include <algorithm>
#include <cstring>

namespace raster {
const wchar_t Name[] = L"FLIF";
const wchar_t Extensions[] = L"FLIF";
const wchar_t Description[] = L"libflif decoder for still and animated FLIF";

class FlifImage final : public Image {
public:
    uint32_t Duration(uint32_t page) const override
    {
        return pages > 1 ? std::max(10u, flif_image_get_frame_delay(flif_decoder_get_image(decoder.get(), page))) : 0;
    }

    bool Decode(uint32_t page, uint8_t* bgra, uint32_t, uint32_t) override
    {
        auto frame = flif_decoder_get_image(decoder.get(), page);
        if (!frame || flif_image_get_width(frame) != width || flif_image_get_height(frame) != height)
            return false;
        const auto stride = size_t{width} * 4;
        for (uint32_t row = 0; row < height; ++row)
            flif_image_read_row_RGBA8(frame, row, bgra + stride * row, stride);
        SwapRedBlue(bgra, size_t{width} * height);
        return true;
    }

    std::unique_ptr<FLIF_DECODER, decltype(&flif_destroy_decoder)> decoder{nullptr, flif_destroy_decoder};
};

bool Recognizes(const wchar_t*, const uint8_t* data, size_t size)
{
    return size >= 4 && !std::memcmp(data, "FLIF", 4);
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    const std::unique_ptr<FLIF_INFO, decltype(&flif_destroy_info)> info{
        flif_read_info_from_memory(bytes.data(), bytes.size()), flif_destroy_info};
    if (!info)
        return {};
    const auto width = flif_info_get_width(info.get());
    const auto height = flif_info_get_height(info.get());
    const auto count = flif_info_num_images(info.get());
    if (!ValidDimensions(width, height) || !count ||
        count > (64ull * 1024 * 1024) / (uint64_t{width} * height))
        return {};

    auto image = std::make_unique<FlifImage>();
    image->decoder.reset(flif_create_decoder());
    if (!image->decoder || !flif_decoder_decode_memory(image->decoder.get(), bytes.data(), bytes.size()) ||
        flif_decoder_num_images(image->decoder.get()) != count ||
        !flif_decoder_get_image(image->decoder.get(), 0))
        return {};
    image->width = width;
    image->height = height;
    image->pages = static_cast<uint32_t>(count);
    image->alpha = true;
    return image;
}
}
