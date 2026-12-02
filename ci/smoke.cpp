#include "../PicView/Base64Image.h"
#include "../PicView/PVDInterface/PictureViewPlugin.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>

namespace {
bool LoadAndCheck(const std::filesystem::path& path, const char* entry, bool initialize = true) {
    std::fwprintf(stderr, L"Checking %ls\n", path.filename().c_str());
    const DWORD flags = initialize
        ? LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
        : DONT_RESOLVE_DLL_REFERENCES;
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, flags);
    if (!module) {
        std::fwprintf(stderr, L"Could not load %ls (Win32 error %lu)\n", path.c_str(), GetLastError());
        return false;
    }
    const bool found = GetProcAddress(module, entry) != nullptr;
    FreeLibrary(module);
    if (!found) std::fprintf(stderr, "Missing export: %s\n", entry);
    return found;
}

bool CheckWrappedImage(const char* source, const wchar_t* expectedExt) {
    auto image = Base64Image::Open(L"photo.txt", reinterpret_cast<const BYTE*>(source), std::strlen(source));
    if (!image || image->Bytes().size() != 58 || image->Bytes()[54] != 7 ||
        image->Bytes()[55] != 24 || image->Bytes()[56] != 250)
        return false;
    const std::filesystem::path temp(image->Path());
    if (temp.extension() != expectedExt || !std::filesystem::exists(temp))
        return false;
    image.reset();
    return !std::filesystem::exists(temp);
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 1;
    const auto package = std::filesystem::absolute(argv[1]);
    if (!LoadAndCheck(package / L"0PictureView.dll", "GetGlobalInfoW") ||
        !LoadAndCheck(package / L"0PictureView.dl_", "OpenFilePluginW") ||
        // The wrapper installs Far-specific hooks from DllMain.
        !LoadAndCheck(package / argv[2], "InitPlugin", false))
        return 2;
    for (const auto* name : {L"GDIPlus.pvd", L"WIC.pvd", L"EBMP.pvd", L"JLS.pvd", L"WebP.pvd",
                             L"Flif.pvd", L"Bpg.pvd", L"DjVu.pvd", L"Pjg.pvd", L"ITP.pvd"}) {
        if (!LoadAndCheck(package / name, "pvdInit2")) return 3;
    }
    if (!CheckWrappedImage("Qk06AAAAAAAAADYAAAAoAAAAAQAAAAEAAAABABgAAAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAABxj6AA==", L".bmp") ||
        !CheckWrappedImage("data:image/png;base64,Qk06AAAAAAAAADYAAAAoAAAAAQAAAAEAAAABABgAAAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAABxj6AA%3D%3D", L".bmp")) {
        std::fputs("Base64 unpacking or temporary-file cleanup failed\n", stderr);
        return 4;
    }
    std::puts("PictureView, Far3Wrap, ten decoders and Base64 unpacking verified");
    return 0;
}
