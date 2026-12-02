// Base64 parsing adapted from https://github.com/iyudincev/base64.pvd, release 1.1.
// Copyright (c) 2026 Igor Yudintsev. See LICENSE-Base64.txt.
#include "Base64Image.h"

#include <objbase.h>
#include <algorithm>
#include <cstring>
#include <string_view>

namespace {
constexpr size_t MaxEncodedBytes = 256u * 1024 * 1024;

bool IsWhitespace(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

bool AsciiEqual(std::string_view text, std::string_view lower) {
    if (text.size() != lower.size()) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if ((ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch) != lower[i]) return false;
    }
    return true;
}

bool FindPayload(std::string_view& text, bool& dataUrl, std::string_view& subtype) {
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    while (!text.empty() && IsWhitespace(text.front())) text.remove_prefix(1);
    dataUrl = AsciiEqual(text.substr(0, 5), "data:");
    if (!dataUrl) return !text.empty();

    const size_t comma = text.find(',');
    if (comma == text.npos) return false;
    const auto header = text.substr(5, comma - 5);
    constexpr std::string_view marker = ";base64";
    if (header.size() <= 6 + marker.size() || !AsciiEqual(header.substr(0, 6), "image/") ||
        !AsciiEqual(header.substr(header.size() - marker.size()), marker)) return false;

    subtype = header.substr(6, header.find(';') - 6);
    if (subtype.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$&^_.+-") != subtype.npos ||
        subtype.empty()) return false;
    for (const char ch : header) {
        if (ch <= ' ' || ch >= 0x7f) return false;
    }
    text.remove_prefix(comma + 1);
    return !text.empty();
}

int HexDigit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

int Base64Digit(char ch) {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

bool DecodeBase64(std::string_view text, bool dataUrl, std::vector<BYTE>& out) {
    // Most files are already binary images. Delay the large allocation until a text prefix has decoded.
    out.reserve(std::min(text.size() * 3 / 4, size_t{4096}));
    unsigned pending = 0, bits = 0, padding = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        char ch = text[i];
        if (dataUrl && ch == '%') {
            if (text.size() - i < 3) return false;
            const int high = HexDigit(text[i + 1]);
            const int low = HexDigit(text[i + 2]);
            if (high < 0 || low < 0) return false;
            ch = static_cast<char>(high * 16 + low);
            i += 2;
        }
        if (IsWhitespace(ch)) continue;
        if (ch == '=') {
            if (++padding > 2) return false;
            continue;
        }
        const int digit = Base64Digit(ch);
        if (digit < 0 || padding) return false;
        pending = (pending << 6) | static_cast<unsigned>(digit);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<BYTE>(pending >> bits));
            pending &= (1u << bits) - 1;
        }
    }
    // The last quantum may omit padding, but its unused bits must be zero.
    return !out.empty() && !pending && bits != 6 && (!padding || padding == bits / 2);
}

bool IsExtension(std::wstring_view extension) {
    if (extension.empty() || extension.size() > 16) return false;
    return extension.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == extension.npos;
}

std::wstring TypeHint(const wchar_t* source, std::string_view subtype) {
    if (AsciiEqual(subtype, "vnd.microsoft.icon")) return L"ico";
    if (AsciiEqual(subtype, "vnd.djvu")) return L"djvu";
    if (AsciiEqual(subtype, "svg+xml")) return L"svg";
    if (AsciiEqual(subtype.substr(0, 2), "x-")) subtype.remove_prefix(2);
    std::wstring hint(subtype.begin(), subtype.end());
    if (IsExtension(hint)) return hint;

    std::wstring_view name(source);
    name.remove_prefix(name.find_last_of(L"\\/") + 1);
    auto dot = name.rfind(L'.');
    if (dot == name.npos) return {};
    hint = name.substr(dot + 1);
    if (Base64Image::IsWrappedExtension(hint.c_str()) || _wcsicmp(hint.c_str(), L"txt") == 0) {
        name = name.substr(0, dot);
        dot = name.rfind(L'.');
        if (dot == name.npos) return {};
        hint = name.substr(dot + 1);
    }
    return IsExtension(hint) ? hint : std::wstring{};
}

bool IsJpegLs(const std::vector<BYTE>& data) {
    // Locate the JPEG-LS frame marker without matching marker bytes inside metadata.
    for (size_t i = 2; i + 3 < data.size() && data[i] == 0xff;) {
        const BYTE marker = data[++i];
        if (marker == 0xff) continue;
        if (marker == 0xf7) return true;
        if (marker == 0xda || marker == 0xd9) return false;
        const size_t length = (size_t{data[i + 1]} << 8) | data[i + 2];
        if (length < 2) return false;
        i += length + 1;
    }
    return false;
}

std::wstring FileExtension(const std::vector<BYTE>& data, const std::wstring& hint) {
    const auto has = [&](size_t pos, std::string_view magic) {
        return pos + magic.size() <= data.size() && std::memcmp(data.data() + pos, magic.data(), magic.size()) == 0;
    };
    using namespace std::literals;
    if (has(0, "\x89PNG\r\n\x1a\n"sv)) return L"png";
    if (has(0, "\xff\xd8\xff"sv)) return IsJpegLs(data) ? L"jls" : L"jpg";
    if (has(0, "GIF87a"sv) || has(0, "GIF89a"sv)) return L"gif";
    if (has(0, "RIFF"sv) && has(8, "WEBP"sv)) return L"webp";
    if (has(0, "II\x2A\0"sv) || has(0, "MM\0\x2A"sv)) return L"tiff";
    if (has(0, "\0\0\1\0"sv)) return L"ico";
    if (has(0, "\xd7\xcd\xc6\x9a"sv) || has(0, "\1\0\11\0"sv) || has(0, "\2\0\11\0"sv)) return L"wmf";
    if (has(0, "\1\0\0\0"sv) && has(40, " EMF"sv)) return L"emf";
    if (has(0, "AT&TFORM"sv)) return L"djvu";
    if (has(0, "BPG\xfb"sv)) return L"bpg";
    if (has(0, "FLIF"sv)) return L"flif";
    if (has(0, "JS"sv)) return L"pjg";
    if (has(0, "BM"sv)) {
        const bool planar = has(10, "\x36\0\0\0\x28\0\0\0"sv) && has(26, "\3\0"sv);
        return planar || _wcsicmp(hint.c_str(), L"ebmp") == 0 ? L"ebmp" : L"bmp";
    }
    if (has(4, "ftyp"sv)) {
        if (has(8, "avif"sv) || has(8, "avis"sv)) return L"avif";
        if (has(8, "heic"sv) || has(8, "heix"sv) || has(8, "mif1"sv) || has(8, "msf1"sv)) return L"heic";
    }
    // Preserve hints for installed decoders that require a file suffix.
    // The temporary file is only for image readers, so avoid shell link and executable suffixes.
    for (const auto* reserved : {L"lnk", L"url", L"exe", L"dll", L"com", L"scr", L"cpl", L"cmd", L"bat", L"ps1"}) {
        if (_wcsicmp(hint.c_str(), reserved) == 0) return L"bin";
    }
    return hint.empty() ? L"bin" : hint;
}
}

bool Base64Image::IsWrappedExtension(const wchar_t* extension) {
    return extension && (_wcsicmp(extension, L"base64") == 0 || _wcsicmp(extension, L"b64") == 0);
}

std::shared_ptr<Base64Image> Base64Image::Open(const wchar_t* source, const BYTE* buffer, size_t size) try {
    if (!source || !buffer || !size || size > MaxEncodedBytes) return {};
    std::string_view text(reinterpret_cast<const char*>(buffer), size);
    bool dataUrl = false;
    std::string_view subtype;
    if (!FindPayload(text, dataUrl, subtype)) return {};
    if (Base64Digit(text.front()) < 0 && (!dataUrl || (text.front() != '%' && !IsWhitespace(text.front()))))
        return {};

    auto image = std::make_shared<Base64Image>();
    if (!DecodeBase64(text, dataUrl, image->bytes)) return {};
    if (!image->WriteFileWithExtension(FileExtension(image->bytes, TypeHint(source, subtype)))) return {};
    return image;
} catch (const std::bad_alloc&) {
    return {};
}

bool Base64Image::WriteFileWithExtension(const std::wstring& extension) {
    wchar_t tempDir[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempDir);
    GUID id{};
    wchar_t idText[40]{};
    if (!length || length >= MAX_PATH || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, idText, 40))
        return false;
    std::wstring candidate(tempDir, length);
    candidate += L"PictureView-";
    candidate += idText;
    candidate += L'.';
    candidate += extension;
    const HANDLE file = CreateFileW(candidate.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    path.swap(candidate);
    DWORD written = 0;
    const bool done = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
    return done && written == bytes.size();
}

Base64Image::~Base64Image() {
    if (!path.empty()) DeleteFileW(path.c_str());
}
