#!/usr/bin/env bash
# Run inside Haiku's pinned x86_gcc2h cross-compiler container.
set -euo pipefail
cd "$(dirname "$0")/../.."
work="$PWD/build/haiku-x86"
output="$PWD/dist/haiku/haiku-x86"
mkdir -p "$work/sdl" "$output"
sdk=${HAIKU_X86_SDK:-/tools/cross-tools-x86}
cc="$sdk/bin/i586-pc-haiku-gcc"
cxx="$sdk/bin/i586-pc-haiku-g++"
[[ $("$cc" -dumpmachine) == i586-pc-haiku ]]
"$cc" --version

archive="$work/sdl.tar.gz"
sha=5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb
if [[ ! -f "$archive" ]] || ! echo "$sha  $archive" | sha256sum -c --status; then
    curl --fail --location --retry 3 --output "$archive.tmp" \
        https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.20
    echo "$sha  $archive.tmp" | sha256sum -c
    mv "$archive.tmp" "$archive"
fi
tar xf "$archive" --strip-components=1 -C "$work/sdl"
# Fix SDL 3.4.20's OpenGL-off build on Haiku: include the native declarations
# explicitly and let relative mouse mode select the existing software view.
sed -i '/^#include <InterfaceKit.h>/a #include <Application.h>\n#include <WindowScreen.h>' \
    "$work/sdl/src/core/haiku/SDL_BApp.h"
sed -i 's/BView \*_SDL_View = bewin->GetGLView();/BView *_SDL_View = nullptr;/' \
    "$work/sdl/src/video/haiku/SDL_bvideo.cc"

# SDL's native Haiku video/audio drivers are used; OpenGL isn't needed by
# Minicraft and is deliberately not pulled in from the SDK or the host.
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$work/prefix/lib/pkgconfig"
cmake -S "$work/sdl" -B "$work/sdl-build" \
    -DCMAKE_SYSTEM_NAME=Haiku -DCMAKE_SYSTEM_PROCESSOR=i586 \
    -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_INSTALL_PREFIX="$work/prefix"
cmake --build "$work/sdl-build" --parallel "${JOBS:-4}"
cmake --install "$work/sdl-build"

# The native Haiku backend has C++ objects; retain gcc for the game C sources.
make -j"${JOBS:-4}" SDL=3 CC="$cc" PYTHON=false \
    SDL3_FOUND=yes SDL3_CFLAGS="-I$work/prefix/include" \
    SDL3_LIBS="$work/prefix/lib/libSDL3.a -lroot -lbe -lmedia -lgame -ldevice -ltextencoding -ltracker -lstdc++" \
    BUILD_DIR="$work/game" OUT="$output/minicraft"
cp LICENSE "$output/"
cp "$work/sdl/LICENSE.txt" "$output/SDL-LICENSE.txt"
cp config/haiku/README.md "$output/README.md"
