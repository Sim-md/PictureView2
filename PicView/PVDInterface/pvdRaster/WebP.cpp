#include "Raster.h"

#include <webp/decode.h>
#include <webp/demux.h>
#include <algorithm>
#include <cstring>

namespace raster {
const wchar_t Name[] = L"WebP";
const wchar_t Extensions[] = L"WEBP";
const wchar_t Description[] = L"libwebp decoder for still and animated WebP";

class WebPImage final : public Image {
public:
    explicit WebPImage(std::vector<uint8_t> bytes) : source(std::move(bytes)) {}

    uint32_t Duration(uint32_t page) const override
    {
        return durations.empty() ? 0 : durations[page];
    }

    bool Decode(uint32_t page, uint8_t* bgra, uint32_t, uint32_t) override
    {
        const size_t length = size_t{width} * height * 4;
        if (!animation)
            return WebPDecodeBGRAInto(source.data(), source.size(), bgra, length, width * 4) != nullptr;
        if (page < nextFrame) {
            WebPAnimDecoderReset(animation.get());
            nextFrame = 0;
        }
        uint8_t* canvas = nullptr;
        int timestamp = 0;
        while (nextFrame <= page) {
            if (!WebPAnimDecoderGetNext(animation.get(), &canvas, &timestamp)) {
                WebPAnimDecoderReset(animation.get());
                nextFrame = 0;
                return false;
            }
            ++nextFrame;
        }
        std::memcpy(bgra, canvas, length);
        return true;
    }

    std::vector<uint8_t> source;
    std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> animation{nullptr, WebPAnimDecoderDelete};
    std::vector<uint32_t> durations;
    uint32_t nextFrame = 0;
};

bool Recognizes(const wchar_t*, const uint8_t* data, size_t size)
{
    return size >= 12 && !std::memcmp(data, "RIFF", 4) && !std::memcmp(data + 8, "WEBP", 4);
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    WebPBitstreamFeatures features{};
    if (WebPGetFeatures(bytes.data(), bytes.size(), &features) != VP8_STATUS_OK ||
        !ValidDimensions(features.width, features.height))
        return {};
    auto image = std::make_unique<WebPImage>(std::move(bytes));
    image->width = features.width;
    image->height = features.height;
    image->pages = 1;
    image->alpha = features.has_alpha != 0;
    if (!features.has_animation)
        return image;

    const WebPData data{image->source.data(), image->source.size()};
    WebPAnimDecoderOptions options{};
    if (!WebPAnimDecoderOptionsInit(&options))
        return {};
    options.color_mode = MODE_BGRA;
    image->animation.reset(WebPAnimDecoderNew(&data, &options));
    if (!image->animation)
        return {};
    const auto demux = WebPAnimDecoderGetDemuxer(image->animation.get());
    const auto count = WebPDemuxGetI(demux, WEBP_FF_FRAME_COUNT);
    if (!count || count > 100000)
        return {};
    image->durations.reserve(count);
    WebPIterator frame{};
    if (!WebPDemuxGetFrame(demux, 1, &frame))
        return {};
    do {
        image->durations.push_back(std::max(10, frame.duration));
    } while (WebPDemuxNextFrame(&frame));
    WebPDemuxReleaseIterator(&frame);
    if (image->durations.size() != count)
        return {};
    image->pages = count;
    image->alpha = true;
    return image;
}
}
