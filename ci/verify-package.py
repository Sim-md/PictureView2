import struct
import sys
from pathlib import Path


arch, folder = sys.argv[1:]
package = Path(folder)
machine = {"x86": 0x014C, "x64": 0x8664, "arm64": 0xAA64}[arch]
wrapper = "Far3Wrap.dll" if arch == "x86" else "Far3Wrap64.dll"
required = {
    "0PictureView.dll", "0PictureView.dl_", wrapper, "0PictureView.ini",
    "GDIPlus.pvd", "WIC.pvd", "EBMP.pvd", "JLS.pvd", "WebP.pvd", "Flif.pvd",
    "Bpg.pvd", "DjVu.pvd", "Pjg.pvd", "ITP.pvd", "SVG.pvd",
    "PictureViewBpg.dll", "PictureViewDjVu.dll", "PictureViewPackJpg.dll",
    "WebView2Loader.dll",
    "LICENSE-Base64.txt", "LICENSE-PictureView.txt", "LICENSE-Far3Wrap.txt",
}
missing = required - {path.name for path in package.iterdir()}
if missing or (package / "Base64.pvd").exists():
    sys.exit(f"Incomplete or outdated package: {sorted(missing)}")

for notice in ("LunaSVG.txt", "PlutoVG.txt", "PlutoVG-FreeType.txt", "PlutoVG-stb.txt",
               "WebView2Loader.txt", "WebView2Loader-NOTICE.txt"):
    if not (package / "licenses" / notice).is_file() or not (package / "licenses" / notice).stat().st_size:
        sys.exit(f"Missing license notice: {notice}")

for path in package.iterdir():
    if path.suffix not in {".dll", ".pvd", ".dl_"}:
        continue
    contents = path.read_bytes()
    pe_offset, = struct.unpack_from("<I", contents, 0x3C)
    if contents[:2] != b"MZ" or contents[pe_offset:pe_offset + 4] != b"PE\0\0":
        sys.exit(f"{path.name} is not a PE binary")
    actual, = struct.unpack_from("<H", contents, pe_offset + 4)
    if actual != machine:
        sys.exit(f"{path.name} architecture is {actual:#06x}, expected {machine:#06x}")
print(f"Verified all {arch} plugin binaries")
