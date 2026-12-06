#!/usr/bin/env bash
# Run with an installed Serenity sysroot and the matching SDL2 port.
set -euo pipefail
cd "$(dirname "$0")/../.."
serenity=$(realpath "${SERENITY_SOURCE_DIR:-/opt/serenity}")
sysroot="$serenity/Build/x86_64/Root"
cc="$serenity/Toolchain/Local/x86_64/bin/x86_64-serenity-gcc"
if [[ ! -x "$cc" || ! -d "$sysroot/usr/local/lib/pkgconfig" ]]; then
    echo 'Expected the SerenityOS GNU toolchain, installed sysroot and SDL2 port.' >&2
    exit 1
fi
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$sysroot/usr/local/lib/pkgconfig"
export PKG_CONFIG_SYSROOT_DIR="$sysroot"
pkg-config --exists sdl2
output=dist/serenity/serenity-x64
mkdir -p "$output"
make -j"${JOBS:-4}" SDL=2 CC="$cc --sysroot=$sysroot" PYTHON=false \
    BUILD_DIR=build/serenity-x64/game OUT="$output/minicraft"
readelf -l "$output/minicraft" | grep -F '/usr/lib/Loader.so'
readelf -d "$output/minicraft" | grep -F 'libSDL2'
if [[ -s "$serenity/SERENITY-REVISION.txt" ]]; then
    cp "$serenity/SERENITY-REVISION.txt" "$output/"
else
    git -C "$serenity" rev-parse HEAD > "$output/SERENITY-REVISION.txt"
fi
cp LICENSE "$output/"
cp config/serenity/README.md "$output/README.md"
