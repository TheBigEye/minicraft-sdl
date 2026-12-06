#!/bin/sh
# Native Haiku x86-64 (the 32-bit release uses the hybrid cross SDK).
set -eu
cd "$(dirname "$0")/../.."
if [ "$(uname -s)/$(uname -m)" != Haiku/x86_64 ]; then
    echo 'Haiku x86-64 host required' >&2
    exit 1
fi
out=dist/haiku/haiku-x64
mkdir -p "$out"
pkg-config --exists sdl3
make -j"${JOBS:-4}" CC=gcc SDL=3 PYTHON=false BUILD_DIR=build/haiku-x64/game OUT="$out/minicraft"
cp LICENSE "$out/"
cp config/haiku/README.md "$out/README.md"
