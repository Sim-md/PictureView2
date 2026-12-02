# PictureView 2 ARM64 compatibility with PictureView 3

Reference distribution: PictureView 3 x64 build 2026.09.30.

| Format or integration | PictureView 2 ARM64 |
| --- | --- |
| JPEG-LS | Opens grayscale and RGB images with CharLS |
| BPG | Opens still images with libbpg |
| FLIF | Opens still and animated images with libflif |
| WebP | Opens lossy and lossless images, including composited animation frames, with libwebp |
| DjVu | Opens single-page and bundled multipage documents with DjVuLibre |
| PJG | Restores packJPG data to JPEG in memory and decodes with WIC |
| Windows thumbnails | Uses the Windows thumbnail cache with a requested size of 2048 pixels |
| JPEG, PNG, BMP and TIFF | Use the existing WIC and GDI+ modules |
| AviSynth EBMP | Opens uncompressed RGB24, RGB32, Y8, YUY2 and common 8-bit planar YUV layouts |

## Verification

The ARM64 PVD interface tests decoded grayscale and color JPEG-LS samples,
WebP animation frames 1 and 100, both frames of a synthetic FLIF animation,
a still BPG, both pages of a bundled DjVu document, and a PJG restored from a
known JPEG. The two FLIF frames matched their input RGB pixels and the PJG
matched the decoded original JPEG. BMP, PNG and TIFF samples opened through
WIC. A JPEG thumbnail was retrieved through the system provider.

Separate Far ARM64 sessions opened test files with all six native format
modules. A trace confirmed the viewer requested successive frames during
automatic WebP and FLIF playback. The Windows thumbnail module was checked
through the PVD interface. The WIC test read both pages of an uncompressed
TIFF with different page sizes. Timing and transparency still need a
side-by-side comparison with PictureView 3.

## Viewer navigation

In the viewing window, `P` toggles page navigation within a multipage image.
`Alt+Shift+PgUp/PgDn` moves up to 20 pages and stops at either end of the
document. `T` is an additional shortcut for End. `Alt+Enter` switches
fullscreen mode. The regular Enter key still closes the viewer.

An isolated Far ARM64 test used console input and checked the selected
page on a 45-page TIFF. It also verified fullscreen switching in both
directions. A native graphics probe on the test machine found OpenGL 4.6
through Mesa/D3D12 and a hardware Direct3D 11 device.

## OpenGL and AviSynth EBMP

The ARM64 display module uploads decoded images to an OpenGL texture and
uses it for scaling and alpha blending. The texture is reused across redraws
of the same frame. It falls back to GDI+ when an OpenGL operation fails.
An isolated Far displayed a 45-page TIFF and switched fullscreen in both
directions with OpenGL. Framebuffer readback confirmed the colors of a
YV12 EBMP and the blending of a semitransparent PNG. A PNG 20,000 pixels
wide went through the GDI+ fallback.

AviSynth+ 3.7.6 ImageWriter created ten test files. RGB24, RGB32, Y8,
YUY2, YV24, YV16, YV12, YUV440, YV411 and YUV410 all matched the
AviSynth ImageSource and point-resampling reference within one RGB level
per channel. EBMP does not store a color matrix or distinguish all YUV
subsampling pairs. The decoder uses Rec.601 and the same default layout
as ImageSource where the actual row padding does not resolve the ambiguity.

## Remaining differences

PictureView 3's specific OpenGL shader modes, interactive JPEG reconstruction,
touch gestures, and other navigation commands still need work. Indirect DjVu
documents that refer to separate external files are outside the bundled
DjVu decoder's scope. The ACDSee and GFL integrations
would need suitable native ARM64 providers. Third-party PictureView 3
decoders such as SVG/SVGZ, OpenEXR, the dedicated AVIF decoder and RPGMVP are
separate from the reference distribution.

See [ARM64-BUILD.md](ARM64-BUILD.md) for the sources and revisions used to
build the modules.
