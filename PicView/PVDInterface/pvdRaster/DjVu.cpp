#include "Raster.h"

#include <windows.h>
#include <ddjvuapi.h>
#include <cstring>

namespace raster {
const wchar_t Name[] = L"DjVu";
const wchar_t Extensions[] = L"DJVU,DJV";
const wchar_t Description[] = L"DjVuLibre decoder for bundled documents";

class DjVuImage final : public Image {
public:
    ~DjVuImage() override
    {
        if (document)
            ddjvu_document_release(document);
        if (context)
            ddjvu_context_release(context);
    }

    uint32_t Duration(uint32_t) const override { return 0; }

    template<class Status>
    bool Await(Status status)
    {
        const auto end = GetTickCount64() + 15000;
        for (;;) {
            while (const auto message = ddjvu_message_peek(context)) {
                if (message->m_any.tag == DDJVU_NEWSTREAM && message->m_newstream.streamid != 0)
                    ddjvu_stream_close(document, message->m_newstream.streamid, 1);
                ddjvu_message_pop(context);
            }
            const auto current = status();
            if (current >= DDJVU_JOB_OK)
                return current == DDJVU_JOB_OK;
            if (GetTickCount64() >= end)
                return false;
            Sleep(5);
        }
    }

    bool PageDimensions(uint32_t page, uint32_t& pageWidth, uint32_t& pageHeight) override
    {
        ddjvu_pageinfo_t info{};
        if (!Await([&] { return ddjvu_document_get_pageinfo(document, page, &info); }))
            return false;
        pageWidth = info.width;
        pageHeight = info.height;
        return true;
    }

    bool Decode(uint32_t page, uint8_t* bgra, uint32_t pageWidth, uint32_t pageHeight) override
    {
        auto release = [](ddjvu_page_t* handle) { ddjvu_page_release(handle); };
        const std::unique_ptr<ddjvu_page_t, decltype(release)> image{
            ddjvu_page_create_by_pageno(document, page), release};
        if (!image || !Await([&] { return ddjvu_page_decoding_status(image.get()); }))
            return false;
        unsigned int masks[] = {0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000};
        const std::unique_ptr<ddjvu_format_t, decltype(&ddjvu_format_release)> format{
            ddjvu_format_create(DDJVU_FORMAT_RGBMASK32, 4, masks), ddjvu_format_release};
        if (!format)
            return false;
        ddjvu_format_set_row_order(format.get(), 1);
        const ddjvu_rect_t bounds{0, 0, pageWidth, pageHeight};
        return ddjvu_page_render(image.get(), DDJVU_RENDER_COLOR, &bounds, &bounds,
                                 format.get(), pageWidth * 4, reinterpret_cast<char*>(bgra)) != 0;
    }

    ddjvu_context_t* context = nullptr;
    ddjvu_document_t* document = nullptr;
};

bool Recognizes(const wchar_t*, const uint8_t* data, size_t size)
{
    return size >= 16 && !std::memcmp(data, "AT&TFORM", 8) &&
        (!std::memcmp(data + 12, "DJVU", 4) || !std::memcmp(data + 12, "DJVM", 4));
}

std::unique_ptr<Image> Open(std::vector<uint8_t> bytes)
{
    auto image = std::make_unique<DjVuImage>();
    image->context = ddjvu_context_create("PictureView2");
    if (!image->context)
        return {};
    image->document = ddjvu_document_create(image->context, nullptr, 0);
    if (!image->document)
        return {};
    ddjvu_stream_write(image->document, 0, reinterpret_cast<const char*>(bytes.data()), bytes.size());
    ddjvu_stream_close(image->document, 0, 0);
    if (!image->Await([&] { return ddjvu_document_decoding_status(image->document); }))
        return {};
    const auto count = ddjvu_document_get_pagenum(image->document);
    if (count <= 0 || ddjvu_document_get_type(image->document) == DDJVU_DOCTYPE_INDIRECT)
        return {};
    image->pages = count;
    return image;
}
}
