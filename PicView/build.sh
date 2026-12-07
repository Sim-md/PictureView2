#!/bin/sh
set -eu

cd "$(dirname "$0")"
src=$PWD
root=$(dirname "$src")
arch=${1:?Usage: sh PicView/build.sh x86|x64|arm64}
case "$arch" in
    x86) target=i686; wrapper=Far3Wrap.dll ;;
    x64) target=x86_64; wrapper=Far3Wrap64.dll ;;
    arm64) target=aarch64; wrapper=Far3Wrap64.dll ;;
    *) echo "Unsupported architecture: $arch" >&2; exit 1 ;;
esac
out=${BUILD_DIR:-"$root/build/$arch"}
case "$out" in
    /*) ;;
    *) echo "BUILD_DIR must be an absolute path" >&2; exit 1 ;;
esac
package="$out/PictureView2"
mkdir -p "$package"
cxx="$target-w64-mingw32-clang++"

build_dll() {
    "$cxx" -shared -static -Wl,--kill-at -std=c++14 -O2 -fms-extensions \
        -fms-compatibility-version=19.20 -D_export= -DUNICODE -D_UNICODE \
        -DNDEBUG -DHIDE_TODO -Wno-c++11-narrowing \
        -Wno-microsoft-enum-forward-reference -Wno-nonportable-include-path "$@"
}

set --
if [ -n "${PICTUREVIEW_WEBVIEW2_SDK:-}" ]; then
    sdk=$PICTUREVIEW_WEBVIEW2_SDK
    include="$out/webview2-include"
    mkdir -p "$package/licenses" "$include"
    # The Microsoft SDK uses EventToken.h, but LLVM-MinGW ships eventtoken.h.
    sed 's/^#include "EventToken\.h"/#include "eventtoken.h"/' \
        "$sdk/build/native/include/WebView2.h" > "$include/WebView2.h"
    set -- -DPICTUREVIEW_WEBVIEW2 -I"$include" SvgAnimation.cpp
    cp "$sdk/build/native/$arch/WebView2Loader.dll" "$package/"
    cp "$sdk/LICENSE.txt" "$package/licenses/WebView2Loader.txt"
    cp "$sdk/NOTICE.txt" "$package/licenses/WebView2Loader-NOTICE.txt"
fi

build_dll -std=c++17 -DPICTUREVIEW_BASE64 Base64Image.cpp "$@" \
    ConEmuSupport.cpp PictureView.cpp PictureView_Class.cpp PictureView_CMYK.cpp \
    PictureView_Configure.cpp PictureView_Display.cpp PictureView_Dlg.cpp \
    PictureView_FileName.cpp PictureView_Panel.cpp PictureView_TitleRepaint.cpp \
    PictureView_Utils.cpp PVDDecoder1.cpp PVDDecoder2.cpp PVDDecoderBase.cpp \
    PVDManager.cpp PVDInterface/BltHelper.cpp PictureView.def \
    -o "$package/0PictureView.dl_" -lshlwapi -lwinmm -lgdi32 -lcomctl32 -lole32 -luuid -lcomdlg32

cd "$root/Far3Wrap/src"
build_dll Loader.cpp Loader.def -o "$package/0PictureView.dll" -lrpcrt4 -lshlwapi
build_dll Far3Wrap.cpp Keyboard3.cpp Memory.cpp SetHook.cpp Far3Wrap.def \
    -o "$package/$wrapper" -ladvapi32 -lrpcrt4 -lshlwapi -luuid

cd "$src/PVDInterface"
build_dll -DPICTUREVIEW_OPENGL pvdGDI/pvdGDI.cpp pvdGDI/OpenGLView.cpp \
    PVD1Helper.cpp PVD2Helper.cpp BltHelper.cpp pvdGDI/pvdGDI.def \
    -o "$package/GDIPlus.pvd" -lgdiplus -lgdi32 -lole32 -luuid -lversion -lopengl32
build_dll pvdWIC/pvdWIC.cpp PVD1Helper.cpp PVD2Helper.cpp pvdWIC/pvdWIC.def \
    -o "$package/WIC.pvd" -lwindowscodecs -lole32 -luuid -lversion
"$cxx" -shared -static -s -Wl,--kill-at -std=c++20 -O2 -Wno-pragma-pack \
    pvdRaster/PvdRaster.cpp pvdRaster/Ebmp.cpp pvdJLS/pvdJLS.def -o "$package/EBMP.pvd"

version=$(cat "$src/VERSION")
sed "s/^Author=<Unknown>/Author=Pavel Skakov \/ Maximus5/; s/^Version=1\.0\.0\.0/Version=$version/" \
    "$root/Far3Wrap/Samples/0PictureView.ini" > "$package/0PictureView.ini"
cp "$src"/lng/PictureView_*.lng "$src"/lng/PictureView_*.hlf "$src/bin.x64/CMYK.png" \
    "$src"/LICENSE-*.txt "$package/"

if [ -n "${PICTUREVIEW_CODEC_SOURCES:-}" ]; then
    sh "$src/build-codecs.sh" "$target" "$package"
fi
