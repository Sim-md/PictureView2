#!/bin/sh
set -eu

destination=${1:?Pass the WebView2 SDK extraction directory}
version=1.0.4370.26
archive=$(mktemp)
trap 'rm -f -- "$archive"' EXIT
curl --fail --silent --show-error --location --retry 3 \
    "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$version/microsoft.web.webview2.$version.nupkg" \
    -o "$archive"
printf '%s  %s\n' 1c0dacac84b70109b3fd42f90c53a0ba942abc3a87590d7a4e0ccd86e4a06cf4 "$archive" | sha256sum --check
unzip -q "$archive" -d "$destination"
