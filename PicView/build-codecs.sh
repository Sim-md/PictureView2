#!/bin/sh
set -eu

cd "$(dirname "$0")"
src=$PWD/PVDInterface
target=${1:?Pass the LLVM-MinGW target architecture}
package=${2:?Pass an absolute path to the PictureView2 package}
deps=${PICTUREVIEW_CODEC_SOURCES:?Set PICTUREVIEW_CODEC_SOURCES to the dependency directory}
case "$package" in /*) ;; *) echo "Package path must be absolute" >&2; exit 1;; esac
case "$deps" in /*) ;; *) echo "Dependency path must be absolute" >&2; exit 1;; esac
charls=${CHARLS_SRC:-"$deps/charls"}
cmake=${CMAKE:-cmake}
cc=$(command -v "$target-w64-mingw32-clang")
cxx=$(command -v "$target-w64-mingw32-clang++")
ar=$(command -v "$target-w64-mingw32-ar")
jobs=${JOBS:-4}

temp=$(mktemp -d)
trap 'rm -rf -- "$temp"' EXIT
mkdir -p "$package" "$temp/include" "$package/licenses"

def="$src/pvdJLS/pvdJLS.def"
build_raster() {
    codec=$1
    shift
    "$cxx" -shared -static -s -Wl,--kill-at -O2 -std=c++20 -Wno-pragma-pack \
        "$src/pvdRaster/PvdRaster.cpp" "$src/pvdRaster/$codec.cpp" "$def" "$@" \
        -o "$package/$codec.pvd"
}

"$cxx" -shared -static -s -Wl,--kill-at -O2 -std=c++17 -DCHARLS_STATIC -Wno-pragma-pack -I"$src" \
    -I"$charls/include" "$src/pvdJLS/pvdJLS.cpp" "$charls"/src/*.cpp "$def" -o "$package/JLS.pvd"

"$cmake" -S "$deps/webp" -B "$temp/webp" -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_SYSTEM_PROCESSOR="$target" -DCMAKE_C_COMPILER="$cc" -DWEBP_BUILD_ANIM_UTILS=OFF \
    -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF -DWEBP_BUILD_GIF2WEBP=OFF \
    -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF \
    -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF -DWEBP_BUILD_LIBWEBPMUX=OFF
"$cmake" --build "$temp/webp" --target webpdemux --parallel "$jobs"
build_raster WebP -I"$deps/webp/src" "$temp/webp/libwebpdemux.a" "$temp/webp/libwebp.a" "$temp/webp/libsharpyuv.a"

"$cmake" -S "$deps/lunasvg" -B "$temp/svg" -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_SYSTEM_PROCESSOR="$target" -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DLUNASVG_BUILD_EXAMPLES=OFF \
    -DLUNASVG_DISABLE_EXTERNAL_RESOURCES=ON
"$cmake" --build "$temp/svg" --target lunasvg --parallel "$jobs"
build_raster SVG -DLUNASVG_BUILD_STATIC -I"$deps/lunasvg/include" \
    "$temp/svg/liblunasvg.a" "$temp/svg/plutovg/libplutovg.a"

(
    # Use a disposable copy for the ARM64 header fix and upstream file layout.
    cp -R "$deps/flif/src" "$deps/flif/extern" "$temp/"
    cd "$temp/src"
    sed -i '/#include <xmmintrin.h>/d; /#define PREFETCH(location) _mm_prefetch/i\    #include <xmmintrin.h>' image/crc32k.hpp
    build_raster Flif -DNDEBUG -DDECODER_ONLY -DFLIF_USE_STB_IMAGE -Wno-deprecated-declarations \
        -I library maniac/chance.cpp maniac/symbol.cpp image/crc32k.cpp image/image.cpp \
        image/image-png.cpp image/image-pnm.cpp image/image-pam.cpp image/image-rggb.cpp \
        image/image-metadata.cpp image/color_range.cpp transform/factory.cpp common.cpp \
        flif-dec.cpp io.cpp ../extern/lodepng.cpp library/flif-interface_dec.cpp
)

(
    # Include only the libbpg decoder objects and expose its public C API.
    mkdir "$temp/bpg"
    cp -R "$deps/bpg/libavcodec" "$deps/bpg/libavutil" "$temp/bpg/"
    cp "$deps/bpg/Makefile" "$deps/bpg/VERSION" "$deps/bpg/config.h" "$deps/bpg/libbpg.c" "$deps/bpg/libbpg.h" "$temp/bpg/"
    cd "$temp/bpg"
    find libavcodec libavutil -type f \( -name '*.o' -o -name '*.d' \) -delete
    make -j "$jobs" libbpg.a CC="$cc" AR="$ar" USE_X265= USE_BPGVIEW=
    "$cc" -shared -static -s "$src/pvdRaster/BpgLibrary.def" \
        -Wl,--whole-archive libbpg.a -Wl,--no-whole-archive \
        -Wl,--out-implib,"$temp/libPictureViewBpg.a" -o "$package/PictureViewBpg.dll"
)
cp "$deps/bpg/libbpg.h" "$temp/include/"
build_raster Bpg -I"$temp/include" "$temp/libPictureViewBpg.a"

(
    cp -R "$deps/djvu/libdjvu" "$temp/"
    cd "$temp/libdjvu"
    # A supplementary Unicode character needs two JSON escapes and a terminator.
    sed -i '/char buffer\[10\];/,/for (int i=0; buffer\[i\]; i++)/ {
        s/char buffer\[10\];/char buffer[16];/
        s/sprintf(buffer,/snprintf(buffer, sizeof(buffer),/
    }' miniexp.cpp
    "$cxx" -static -shared -s -std=c++14 -O2 -DNDEBUG -DWIN32 -DHAVE_NAMESPACES \
        -DDJVUAPI_EXPORT -DDDJVUAPI_EXPORT -DMINILISPAPI_EXPORT \
        -Wno-deprecated-declarations -Wno-register -Werror=format-overflow ./*.cpp \
        -Wl,--out-implib,"$temp/libPictureViewDjVu.a" -o "$package/PictureViewDjVu.dll"
)
build_raster DjVu -I"$deps/djvu/libdjvu" "$temp/libPictureViewDjVu.a"

(
    cd "$deps/packjpg/source"
    "$cxx" -static -shared -s -std=c++17 -O2 -DNDEBUG -DBUILD_DLL \
        aricoder.cpp bitops.cpp codec_pipeline.cpp jpeg_codec.cpp pjg_codec.cpp packjpg_api.cpp \
        -Wl,--out-implib,"$temp/libPictureViewPackJpg.a" -o "$package/PictureViewPackJpg.dll"
)
build_raster Pjg -DUSE_PACKJPG_DLL -I"$deps/packjpg/source" "$temp/libPictureViewPackJpg.a" \
    -lwindowscodecs -lole32 -luuid

"$cxx" -shared -static -s -Wl,--kill-at -O2 -std=c++20 -Wno-pragma-pack \
    "$src/pvdRaster/Thumbnail.cpp" "$def" -lwindowscodecs -lole32 -luuid -lshell32 -lgdi32 \
    -o "$package/ITP.pvd"

cp "$charls/LICENSE.md" "$package/licenses/CharLS.txt"
cp "$deps/webp/COPYING" "$package/licenses/libwebp.txt"
cp "$deps/webp/PATENTS" "$package/licenses/libwebp-PATENTS.txt"
cp "$deps/flif/LICENSE_Apache2" "$package/licenses/libflif-dec.txt"
cp "$deps/bpg/README" "$package/licenses/libbpg-README.txt"
cp "$deps/djvu/COPYING" "$package/licenses/DjVuLibre.txt"
cp "$deps/djvu/COPYRIGHT" "$package/licenses/DjVuLibre-COPYRIGHT.txt"
cp "$deps/packjpg/LICENSE" "$package/licenses/packJPG.txt"
cp "$deps/lunasvg/LICENSE" "$package/licenses/LunaSVG.txt"
cp "$deps/lunasvg/plutovg/LICENSE" "$package/licenses/PlutoVG.txt"
cp "$deps/lunasvg/plutovg/source/FTL.TXT" "$package/licenses/PlutoVG-FreeType.txt"
sed -n '/^ALTERNATIVE A - MIT License$/,/^ALTERNATIVE B - Public Domain/{ /^ALTERNATIVE B - Public Domain/d; p; }' \
    "$deps/lunasvg/plutovg/source/plutovg-stb-image.h" > "$package/licenses/PlutoVG-stb.txt"
cp "$src/../licenses/GPL-3.txt" "$src/../licenses/LGPL-2.1.txt" "$package/licenses/"
