import json
import sys
from pathlib import Path


repo, version, source, destination = sys.argv[1:]
release = json.loads(Path(source).read_text(encoding="utf-8-sig"))
tag = f"v{version}"
if release["tag_name"] != tag or release["draft"] or release["prerelease"]:
    sys.exit(f"{tag} is not a stable published release")

available = {asset["browser_download_url"] for asset in release["assets"]}
links = [
    f"https://github.com/{repo}/releases/download/{tag}/PictureView2-{version}-{arch}.zip"
    for arch in ("arm64", "x86", "x64")
]
if not all(link in available for link in links):
    sys.exit(f"{tag} does not contain all three package ZIPs")

feed = {"assets": [{"browser_download_url": link} for link in links]}
Path(destination).write_text(json.dumps(feed, indent=2) + "\n", encoding="utf-8")
