#!/bin/sh
set -eu

destination=${1:?Pass a directory for the codec source checkouts}
mkdir -p "$destination"
while read -r name url revision; do
    path="$destination/$name"
    mkdir "$path"
    git -C "$path" init -q
    git -C "$path" fetch -q --depth=1 "$url" "$revision"
    git -C "$path" checkout -q --detach FETCH_HEAD
    test "$(git -C "$path" rev-parse HEAD)" = "$revision"
done < "$(dirname "$0")/codec-sources.txt"
