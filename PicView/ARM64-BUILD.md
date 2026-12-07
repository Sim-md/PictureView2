# Building PictureView 2 for Windows

Use a POSIX shell such as WSL with LLVM-MinGW on `PATH`. From the
repository root, choose the architecture of the target Far installation:

```sh
sh PicView/build.sh arm64
sh PicView/build.sh x86
sh PicView/build.sh x64
```

The script builds Picture View 2, the Far 3 loader and wrapper, and the
GDI+ and Windows Imaging Component decoders. It also packages the CMYK
palette, language files, and help files. The output is
`build/<architecture>/PictureView2`. Set `BUILD_DIR` to an absolute path to change
the output directory.

The build includes `EBMP.pvd` and OpenGL drawing in `GDIPlus.pvd`.
The display module uses an OpenGL compatibility context for textured
scaling and alpha blending. It uses GDI+ when a context, texture or buffer
swap is unavailable. The `UseOpenGL` option in the GDI+ module settings
selects whether the module attempts OpenGL.

LLVM-MinGW x86 uses C++ exception handlers at legacy guarded call sites
because the i686 GNU target cannot emit the original SEH tables. Native
Windows faults are caught by those legacy handlers in the x64 and ARM64
builds.

PictureView unwraps files containing Base64 text or an image data URL such
as `data:image/png;base64,...` and opens them with the installed PVD decoders.
Use `pic:example.base64` or `pic:example.txt`. For a format whose decoder
requires a filename extension, keep the image extension in the name
(`example.ebmp.base64`) or use the corresponding image media type. PictureView
keeps the original name in the viewer and removes the temporary image file
when it closes the decoder. The Base64 parser is based on
[base64.pvd 1.1](https://github.com/iyudincev/base64.pvd/releases/tag/1.1)
and the build includes its MIT license.

## Optional PictureView 3 formats

Run `sh ci/fetch-codecs.sh /absolute/path/to/codecs` to get the pinned
source checkouts used in CI. Set `PICTUREVIEW_CODEC_SOURCES` to the absolute path of a directory with the
following dependency checkouts before running the same build. This also
requires CMake and GNU Make. Set `CMAKE` to a CMake executable's absolute path
if needed. Set `CHARLS_SRC` to an absolute path to use a CharLS checkout
outside the dependency directory.

| Directory | Repository | Revision used |
| --- | --- | --- |
| `charls` | https://github.com/team-charls/charls | `14b654dff1efed4d04e278ff3e99f0a486cf20cc` |
| `webp` | https://github.com/webmproject/libwebp | `v1.6.0` |
| `flif` | https://github.com/FLIF-hub/FLIF | `0074d6fd095d27ce81346aa3fbe9bab59105053e` |
| `bpg` | https://github.com/mirrorer/libbpg | `0e2aadbe40fd8b962440caa51a52c558ccdbc791` |
| `djvu` | https://github.com/DjVuLibre/djvulibre | `5fb9bfc934cb153ff9babe34073d0683dcab5d9a` |
| `packjpg` | https://github.com/packjpg/packJPG | `584297f3d46ddf8d95f84405332330f49c2ad36d` |
| `lunasvg` | https://github.com/sammycage/lunasvg | `92b9cea376948512693f83b1cd6ff09bf90a20d6` |

The additional modules cover JPEG-LS, still BPG, FLIF, WebP, bundled DjVu and
packJPG PJG. WebP and FLIF support still images and animated frames. DjVu
supports single-page and bundled multipage documents. PJG is restored to
JPEG in memory and decoded by WIC. Keep the companion
`PictureViewBpg.dll`, `PictureViewDjVu.dll` and `PictureViewPackJpg.dll` next to
the modules that use them. The Windows thumbnail decoder uses the system's
registered thumbnail providers.
The SVG decoder uses LunaSVG and its bundled PlutoVG to rasterize static
SVGs with transparency. External file references are disabled.
Portions of the SVG renderer are copyright © 1996–2014 The FreeType
Project (www.freetype.org). All rights reserved.

To enable SVG animation in the image viewer, run
`sh ci/fetch-webview2.sh /absolute/path/to/webview2` and set
`PICTUREVIEW_WEBVIEW2_SDK` to that directory when building. The package
includes the loader for the selected architecture. At runtime PictureView
uses the installed Microsoft WebView2 Runtime to display SVG as an image
with SMIL and CSS animations. Without the runtime, or in Far's Quick View
panel, it displays the static LunaSVG raster.

The OpenGL path uses PictureView 2's zoom and positioning. PictureView 3's
shader effects and interactive JPEG reconstruction still need separate
implementations.

Copy the `PictureView2` directory to the `Plugins` directory of a
Far Manager installation with the matching architecture. When running Far in
ConEmu, install the matching Far plugin for ConEmu so PictureView can find the visible console
window. Restart Far and run `pic:example.png` in the Far command line.
Close the picture with Esc to return to the file panels.

To use F3, configure a Far file association for the desired image extensions
with `pic:!.!` as the view command.
