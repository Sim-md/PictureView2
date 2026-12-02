#include "Raster.h"

#include <windows.h>
#include <algorithm>
#include <cstring>
#include <cwchar>

namespace raster {
const wchar_t Name[] = L"AviSynth EBMP";
const wchar_t Extensions[] = L"EBMP";
const wchar_t Description[] = L"Uncompressed AviSynth ImageWriter RGB, grayscale and YUV";

namespace {
constexpr size_t headerSize = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);

size_t PaddedRow(size_t bytes)
{
    return (bytes + 3) & ~size_t{3};
}

void ConvertYuv(uint8_t y, uint8_t u, uint8_t v, uint8_t* pixel)
{
    const int luma = 298 * (int{y} - 16);
    const int cb = int{u} - 128;
    const int cr = int{v} - 128;
    pixel[0] = static_cast<uint8_t>(std::clamp((luma + 516 * cb + 128) >> 8, 0, 255));
    pixel[1] = static_cast<uint8_t>(std::clamp((luma - 100 * cb - 208 * cr + 128) >> 8, 0, 255));
    pixel[2] = static_cast<uint8_t>(std::clamp((luma + 409 * cr + 128) >> 8, 0, 255));
    pixel[3] = 255;
}

struct Chroma {
    uint32_t x;
    uint32_t y;
};

class EbmpImage final : public Image {
public:
    uint32_t Duration(uint32_t) const override { return 0; }

    bool Decode(uint32_t, uint8_t* bgra, uint32_t, uint32_t) override
    {
        const uint8_t* data = source.data() + offset;
        const bool bottomUp = !chroma.x && bits != 16;
        const auto planeSize = rowStride * height;
        for (uint32_t y = 0; y < height; ++y) {
            auto row = data + rowStride * (bottomUp ? height - 1 - y : y);
            if (chroma.x) {
                // AviSynth assumes vertically centered MPEG-2 chroma for YV12.
                const uint32_t sampleY = (chroma.x == 2 && chroma.y == 2 && y != 0) ? y - 1 : y;
                const auto u = data + planeSize + chromaStride * (sampleY / chroma.y);
                const auto v = u + chromaStride * (height / chroma.y);
                for (uint32_t x = 0; x < width; ++x, bgra += 4)
                    ConvertYuv(row[x], u[x / chroma.x], v[x / chroma.x], bgra);
            } else if (bits == 16) {
                for (uint32_t x = 0; x < width; x += 2, row += 4, bgra += 8) {
                    ConvertYuv(row[0], row[1], row[3], bgra);
                    ConvertYuv(row[2], row[1], row[3], bgra + 4);
                }
            } else if (bits == 8) {
                for (uint32_t x = 0; x < width; ++x, bgra += 4) {
                    bgra[0] = bgra[1] = bgra[2] = row[x];
                    bgra[3] = 255;
                }
            } else if (bits == 24) {
                for (uint32_t x = 0; x < width; ++x, row += 3, bgra += 4) {
                    std::memcpy(bgra, row, 3);
                    bgra[3] = 255;
                }
            } else {
                std::memcpy(bgra, row, size_t{width} * 4);
                bgra += size_t{width} * 4;
            }
        }
        return true;
    }

    bool SetLayout(uint16_t planes, size_t bytes)
    {
        if (planes == 1) {
            if ((bits != 8 && bits != 16 && bits != 24 && bits != 32) || (bits == 16 && width % 2))
                return false;
            rowStride = PaddedRow(size_t{width} * bits / 8);
            return rowStride * height == bytes;
        }
        if (planes != 3)
            return false;

        // ImageWriter does not label layouts with the same bits per pixel.
        // Try AviSynth ImageReader's default layout first, then use padding
        // and dimensions to identify the alternative when they differ.
        switch (bits) {
        case 24: return TryPlanar({1, 1}, bytes);
        case 16: return TryPlanar({2, 1}, bytes) || TryPlanar({1, 2}, bytes);
        case 12: return TryPlanar({2, 2}, bytes) || TryPlanar({4, 1}, bytes);
        case 9:  return TryPlanar({4, 4}, bytes);
        default: return false;
        }
    }

    bool TryPlanar(Chroma format, size_t bytes)
    {
        if (width % format.x || height % format.y)
            return false;
        rowStride = PaddedRow(width);
        chromaStride = PaddedRow(width / format.x);
        if (rowStride * height + 2 * chromaStride * (height / format.y) != bytes)
            return false;
        chroma = format;
        return true;
    }

    std::vector<uint8_t> source;
    size_t offset = 0;
    size_t rowStride = 0;
    size_t chromaStride = 0;
    uint16_t bits = 0;
    Chroma chroma{};
};
}

bool Recognizes(const wchar_t* path, const uint8_t* data, size_t size)
{
    if (size < headerSize || data[0] != 'B' || data[1] != 'M')
        return false;
    const wchar_t* extension = path ? std::wcsrchr(path, L'.') : nullptr;
    return extension && _wcsicmp(extension, L".ebmp") == 0;
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    if (bytes.size() < headerSize)
        return {};
    std::memcpy(&file, bytes.data(), sizeof(file));
    std::memcpy(&info, bytes.data() + sizeof(file), sizeof(info));
    if (file.bfType != 0x4d42 || file.bfOffBits != headerSize || info.biSize != sizeof(info) ||
        info.biCompression != BI_RGB || info.biWidth <= 0 || info.biHeight <= 0 ||
        !ValidDimensions(info.biWidth, info.biHeight))
        return {};
    auto image = std::make_unique<EbmpImage>();
    image->width = info.biWidth;
    image->height = info.biHeight;
    image->bits = info.biBitCount;
    if (!image->SetLayout(info.biPlanes, bytes.size() - file.bfOffBits))
        return {};
    image->offset = file.bfOffBits;
    image->pages = 1;
    image->alpha = info.biPlanes == 1 && info.biBitCount == 32;
    image->source = std::move(bytes);
    return image;
}
}
