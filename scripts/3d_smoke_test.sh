#!/bin/sh
# =============================================================================
#  scripts/3d_smoke_test.sh -- headless render of the 3D mode, three levels
# =============================================================================
#
#  Builds the game with SDL2, renders one frame of the surface, the first
#  cave and the cloud level, and writes them to <out> as <name>.rgb: three
#  bytes of RGB per pixel, 288 x 176, the renderer's own viewport (the
#  bottom 16 rows of the screen belong to the game's HUD).
#
#      ./scripts/3d_smoke_test.sh /tmp/3d
#      python3 scripts/3d_smoke_view.py /tmp/3d     (needs Pillow)
#
#  Why it exists: the mode is first person, so it can only be judged from
#  inside it, and a headless machine cannot press F7. This drives the same
#  calls the game's loop makes, at each depth, and dumps what came out.
#
#  Needs an SDL2 dev install (headers and libSDL2). Set SDL2_PREFIX to use
#  a private copy (e.g. SDL2_PREFIX=$HOME/sdl2).
# =============================================================================
set -eu

OUT=${1:-/tmp/3d}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-/tmp/3d_smoke_build}

CFLAGS="-O2 -Wall -Wextra -DUSE_SDL2 -DLOG_LEVEL=2 -I $ROOT/source"
LDFLAGS="-lm"

if [ -n "${SDL2_PREFIX:-}" ]; then
    CFLAGS="$CFLAGS -I $SDL2_PREFIX/inc"
    LDFLAGS="-L$SDL2_PREFIX/lib -Wl,-rpath,$SDL2_PREFIX/lib -lSDL2 $LDFLAGS"
else
    CFLAGS="$(pkg-config --cflags sdl2 2>/dev/null || true) $CFLAGS"
    LDFLAGS="$(pkg-config --libs sdl2 2>/dev/null || echo -lSDL2) $LDFLAGS"
fi

rm -rf "$BUILD"
mkdir -p "$BUILD" "$OUT"

# The game's translation units, minus game.c (it carries main()).
for f in $(find "$ROOT/source" -name '*.c' ! -name 'game.c'); do
    cc -c $CFLAGS -o "$BUILD/$(echo "$f" | tr '/' '_' | sed 's/\.c$/.o/')" "$f"
done

# game.c without its main(), and the test with its own.
cc -c $CFLAGS -Dmain=game_main -o "$BUILD/source_game.o" "$ROOT/source/game.c"
cc -c $CFLAGS -o "$BUILD/smoke.o" "$ROOT/scripts/3d_smoke_test.c"

cc -o "$BUILD/smoke" "$BUILD"/*.o $LDFLAGS

SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$BUILD/smoke" "$OUT"
