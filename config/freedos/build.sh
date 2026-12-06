#!/usr/bin/env bash
# Native DOS protected-mode executable, cross-built on Linux x86-64.
set -euo pipefail
cd "$(dirname "$0")/../.."
work="$PWD/build/freedos-x86"
out="$PWD/dist/freedos/freedos-x86"
mkdir -p "$work" "$out"

fetch_file() {
    local url=$1 sha=$2 file=$3
    if [[ ! -f "$file" ]] || ! echo "$sha  $file" | sha256sum -c --status; then
        curl --fail --location --retry 3 --output "$file.tmp" "$url"
        echo "$sha  $file.tmp" | sha256sum -c
        mv "$file.tmp" "$file"
    fi
}

fetch_tar() {
    local url=$1 sha=$2 file=$3 dest=$4
    fetch_file "$url" "$sha" "$file"
    if [[ ! -f "$dest/.source-$sha" ]]; then
        mkdir -p "$dest"
        tar xf "$file" --strip-components=1 -C "$dest"
        touch "$dest/.source-$sha"
    fi
}

fetch_tar https://github.com/andrewwutw/build-djgpp/releases/download/v3.4/djgpp-linux64-gcc1220.tar.bz2 \
    8464f17017d6ab1b2bb2df4ed82357b5bf692e6e2b7fee37e315638f3d505f00 "$work/djgpp.tar.bz2" "$work/djgpp"
# SDL 3.4 releases lack the native DOS backend. Pin a tested upstream commit
# with DJGPP support rather than compiling a moving main branch in releases.
fetch_tar https://codeload.github.com/libsdl-org/SDL/tar.gz/61c9109564eefeb5fb84c8c0a69e529cffb065bc \
    d459e0d684e11e3f861e257811c94ac2585dd153c757c8e7347c98bfdc8dfafd "$work/sdl.tar.gz" "$work/sdl"

export PATH="$work/djgpp/bin:$PATH"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$work/prefix/lib/pkgconfig"
cc="$work/djgpp/bin/i586-pc-msdosdjgpp-gcc"
if ! "$work/djgpp/bin/i586-pc-msdosdjgpp-ar" --version >/dev/null; then
    echo 'The DJGPP cross tools need Linux libfl.so.2 (libfl2 on Debian/Ubuntu).' >&2
    exit 1
fi
cmake -S "$work/sdl" -B "$work/sdl-build" \
    -DCMAKE_TOOLCHAIN_FILE="$work/sdl/build-scripts/i586-pc-msdosdjgpp.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$work/prefix" \
    -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_AUDIO=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF
cmake --build "$work/sdl-build" --parallel "${JOBS:-4}"
cmake --install "$work/sdl-build"
make -j"${JOBS:-4}" CC="$cc" SDL=3 NO_AUDIO=1 PYTHON=false \
    SDL3_LIBS="$(pkg-config --static --libs sdl3)" \
    BUILD_DIR="$work/game" OUT="$work/minicrft.exe"
# GCC's stubify tool creates a lowercase .exe. Stage exactly one 8.3 filename
# (DOS is case-insensitive) instead of linking straight to an uppercase path.
install -m 755 "$work/minicrft.exe" "$out/MINICRFT.EXE"
rm -f "$out/MINICRFT.exe" "$out/CWSDPMI.SWP"

# Unmodified DPMI host for DOS/FreeDOS, with its redistribution notice.
fetch_file https://www.delorie.com/pub/djgpp/current/v2misc/csdpmi7b.zip \
    deacda0488e1cdd7c4a9f32fab45662b34c0ed6b2d7d4d13bc07041b62004a8c "$work/csdpmi7b.zip"
unzip -p "$work/csdpmi7b.zip" bin/CWSDPMI.EXE > "$out/CWSDPMI.EXE"
unzip -p "$work/csdpmi7b.zip" bin/cwsdpmi.doc > "$out/CWSDPMI.TXT"
cp LICENSE "$out/"
cp "$work/sdl/LICENSE.txt" "$out/SDL-LICENSE.txt"
cp config/freedos/README.md "$out/README.md"
