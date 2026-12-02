#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace raster {
struct Image {
    virtual ~Image() = default;
    virtual uint32_t Duration(uint32_t page) const = 0;
    virtual bool PageDimensions(uint32_t, uint32_t& pageWidth, uint32_t& pageHeight)
    {
        pageWidth = width;
        pageHeight = height;
        return true;
    }
    virtual bool Decode(uint32_t page, uint8_t* bgra, uint32_t pageWidth, uint32_t pageHeight) = 0;

    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pages = 0;
    bool alpha = false;
};

inline bool ValidDimensions(uint32_t width, uint32_t height)
{
    return width && height && uint64_t{width} * height <= 64ull * 1024 * 1024;
}

inline void SwapRedBlue(uint8_t* pixels, size_t count)
{
    for (size_t i = 0; i < count; ++i, pixels += 4) {
        const auto red = pixels[0];
        pixels[0] = pixels[2];
        pixels[2] = red;
    }
}

extern const wchar_t Name[];
extern const wchar_t Extensions[];
extern const wchar_t Description[];
bool Recognizes(const wchar_t* path, const uint8_t* data, size_t size);
std::unique_ptr<Image> Open(std::vector<uint8_t> bytes);
}
