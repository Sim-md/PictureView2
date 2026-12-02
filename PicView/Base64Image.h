#pragma once

#include <windows.h>
#include <memory>
#include <string>
#include <vector>

class Base64Image {
public:
    static bool IsWrappedExtension(const wchar_t* extension);
    static std::shared_ptr<Base64Image> Open(const wchar_t* source, const BYTE* buffer, size_t size);
    ~Base64Image();

    const std::vector<BYTE>& Bytes() const { return bytes; }
    const wchar_t* Path() const { return path.c_str(); }

private:
    bool WriteFileWithExtension(const std::wstring& extension);

    std::vector<BYTE> bytes;
    std::wstring path;
};
