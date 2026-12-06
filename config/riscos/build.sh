#!/usr/bin/env bash
# Cross-build a RISC OS 5 / ARM32 binary on Linux x86-64.
set -euo pipefail
cd "$(dirname "$0")/../.."
work="$PWD/build/riscos-arm32"
output="$PWD/dist/riscos/riscos-arm32"
mkdir -p "$work" "$output"

fetch() {
    local url=$1 sha=$2 file=$3
    if [[ ! -f "$file" ]] || ! echo "$sha  $file" | sha256sum -c --status; then
        curl --fail --location --retry 3 --output "$file.tmp" "$url"
        echo "$sha  $file.tmp" | sha256sum -c
        mv "$file.tmp" "$file"
    fi
}

sdk="$work/sdk"
sdl="$work/sdl"
fetch https://github.com/adyoull/riscos-crossdev/releases/download/v1.11/riscos-crossdev-toolchain-1.11-x86_64-linux.tar.xz \
    2998d87ef178112837ee76953da298aba5a893051a9c0d89d5630c1fcbb1af42 "$work/gccsdk.tar.xz"
fetch https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.20 \
    5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb "$work/sdl.tar.gz"
for pair in "gccsdk.tar.xz:$sdk" "sdl.tar.gz:$sdl"; do
    archive=${pair%%:*}
    dest=${pair#*:}
    if [[ ! -f "$dest/.extracted" ]]; then
        mkdir -p "$dest"
        tar xf "$work/$archive" --strip-components=1 -C "$dest"
        touch "$dest/.extracted"
    fi
done

cc="$sdk/bin/arm-riscos-gnueabihf-gcc"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$work/prefix/lib/pkgconfig"
cmake -S "$sdl" -B "$work/sdl-build" \
    -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=arm \
    -DCMAKE_C_COMPILER="$cc" -DRISCOS=ON -DSDL_PTHREADS=ON -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_INSTALL_PREFIX="$work/prefix"
cmake --build "$work/sdl-build" --parallel "${JOBS:-4}"
cmake --install "$work/sdl-build"

# ,e1f lets RISC OS-aware archive tools restore the native ELF filetype.
exe="$output/minicraft,e1f"
make -j"${JOBS:-4}" SDL=3 CC="$cc" PYTHON=false \
    SDL3_LIBS="$(pkg-config --static --libs sdl3)" \
    BUILD_DIR="$work/game" OUT="$exe"
header=$(readelf -h "$exe")
grep -E 'Class: +ELF32$' <<< "$header"
grep -E 'Machine: +ARM$' <<< "$header"
grep -F 'Version5 EABI' <<< "$header"
libs=$(readelf -d "$exe")
if grep -q '(NEEDED)' <<< "$libs"; then
    echo 'Expected static RISC OS ELF, found shared dependencies' >&2
    exit 1
fi
"$sdk/bin/arm-riscos-gnueabihf-nm" "$exe" | grep -E ' [Dd] RISCOS_bootstrap$'
"$sdk/bin/arm-riscos-gnueabihf-strip" --strip-debug "$exe"
cp LICENSE "$output/"
cp "$sdl/LICENSE.txt" "$output/SDL-LICENSE.txt"
cp config/riscos/README.md "$output/README.md"
