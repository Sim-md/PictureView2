#!/bin/sh
set -eu
BUILD_DIR=${BUILD_DIR:-"$(cd "$(dirname "$0")/.." && pwd)/build-arm64"}
export BUILD_DIR
exec sh "$(dirname "$0")/build.sh" arm64
