# PictureView 2 for Far Manager

PictureView 2 displays images in Far Manager on Windows ARM64, x86 and x64.
The full build includes SVG, WebP and FLIF animation, multipage TIFF
and DjVu, JPEG-LS, BPG, packJPG and AviSynth EBMP. PictureView can also pass
Base64 files and image data URLs to the installed decoders.

- [Download the latest release](https://github.com/Sim-md/PictureView2/releases/latest)
- [Build and test status](https://github.com/Sim-md/PictureView2/actions/workflows/build.yml)
- [Build instructions](PicView/ARM64-BUILD.md)

Copy the `PictureView2` folder from the ZIP for your Far architecture into
Far Manager's `Plugins` folder and restart Far. Keep your existing
`0PictureView.ini` when updating an installation. If you installed an
earlier test build with a separate `Base64.pvd`, move that file out of
the plugin directory. Base64 support is now in PictureView itself.

In the Far command line, try `pic:logo.svg`, `pic:photo.base64` or
`pic:"C:\Downloads\photo.txt"`. For images inside Base64 files, the
original filename stays in the viewer. Animated SVGs use the installed
Microsoft WebView2 Runtime. The viewer shows a static SVG when that runtime
is unavailable. Formats available through WIC
depend on the codecs installed in Windows.

For Renewal, add the PictureView 2 entry from [Renewal.xml](Renewal.xml)
to Renewal's `RenewalCustom.xml` under `<pd>`. Replace an existing entry
with the same plugin GUID. Enable its custom update source in Renewal.
Renewal selects the ZIP for the running Far architecture and restarts
Far to replace the loaded wrapper. GitHub Actions updates the
`renewal-feed` branch after publication, with one download link per
architecture.

This repository preserves the PictureView 2 and Far3Wrap history from
[the FarPluginsArchive source archive](https://github.com/FarPluginsArchive/farplug-Maximus-archive).
The plugin and wrapper licenses are in [PicView](PicView), and every
full release includes the codec license notices. The codec source
revisions are recorded in [ci/codec-sources.txt](ci/codec-sources.txt).

GitHub Actions builds all three architectures and tests DLL loading on Windows.
A new version in `PicView/VERSION` is published after all checks pass on `main`.
