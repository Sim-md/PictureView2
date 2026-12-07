#include "Raster.h"

#include <lunasvg.h>
#include <cmath>
#include <cwchar>
#include <string_view>

namespace raster {
const wchar_t Name[] = L"SVG";
const wchar_t Extensions[] = L"SVG";
const wchar_t Description[] = L"LunaSVG decoder for static scalable vector graphics";

namespace {
std::string_view SvgText(const uint8_t* data, size_t size)
{
    std::string_view text(reinterpret_cast<const char*>(data), size);
    if (text.starts_with("\xef\xbb\xbf"))
        text.remove_prefix(3);
    return text;
}

bool StartsWithTag(std::string_view text, std::string_view tag)
{
    if (!text.starts_with(tag) || text.size() == tag.size())
        return false;
    return std::string_view(" \t\r\n/>").find(text[tag.size()]) != std::string_view::npos;
}

class SvgImage final : public Image {
public:
    explicit SvgImage(std::unique_ptr<lunasvg::Document> document) : document(std::move(document)) {}

    uint32_t Duration(uint32_t) const override { return 0; }

    bool Decode(uint32_t, uint8_t* bgra, uint32_t pageWidth, uint32_t pageHeight) override
    {
        lunasvg::Bitmap bitmap(bgra, pageWidth, pageHeight, pageWidth * 4);
        if (bitmap.isNull())
            return false;
        bitmap.clear(0);
        document->render(bitmap, lunasvg::Matrix::scaled(
            pageWidth / document->width(), pageHeight / document->height()));
        bitmap.convertToRGBA();
        SwapRedBlue(bgra, size_t{pageWidth} * pageHeight);
        return true;
    }

private:
    std::unique_ptr<lunasvg::Document> document;
};
}

bool Recognizes(const wchar_t* path, const uint8_t* data, size_t size)
{
    if (path) {
        const auto length = std::wcslen(path);
        if (length >= 4 && _wcsicmp(path + length - 4, L".svg") == 0)
            return true;
    }

    // Base64 without a filename hint uses a temporary .bin file.
    auto text = SvgText(data, size);
    for (;;) {
        const auto start = text.find_first_not_of(" \t\r\n");
        if (start == text.npos)
            return false;
        text.remove_prefix(start);
        const auto endMarker = text.starts_with("<?") ? "?>" : text.starts_with("<!--") ? "-->" : "";
        if (!*endMarker)
            return StartsWithTag(text, "<svg") || StartsWithTag(text, "<!DOCTYPE svg");
        const auto end = text.find(endMarker, 2);
        if (end == text.npos)
            return false;
        text.remove_prefix(end + std::char_traits<char>::length(endMarker));
    }
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    const auto text = SvgText(bytes.data(), bytes.size());
    auto document = lunasvg::Document::loadFromData(text.data(), text.size());
    if (!document)
        return {};

    constexpr float MaxSide = 32768;
    const auto width = std::ceil(document->width());
    const auto height = std::ceil(document->height());
    if (!(width > 0 && width <= MaxSide && height > 0 && height <= MaxSide)
        || !ValidDimensions(static_cast<uint32_t>(width), static_cast<uint32_t>(height)))
        return {};

    auto image = std::make_unique<SvgImage>(std::move(document));
    image->width = static_cast<uint32_t>(width);
    image->height = static_cast<uint32_t>(height);
    image->pages = 1;
    image->alpha = true;
    return image;
}
}
