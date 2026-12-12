/*
 * 3d_smoke_test.c - Boots the game with no window and dumps one frame of the
 *                   first-person view per level, so the renderer can be
 *                   looked at on a machine that cannot press F7.
 *
 * The dumps are 288x176 RGB triples, one per pixel, in row-major order;
 * scripts/3d_smoke_view.py turns them into PNGs. The viewport is the whole
 * 3D picture; the 16-row HUD strip is drawn by the game on top of it and is
 * not part of this dump, which is deliberate - the HUD is ordinary 2D code
 * and is reviewed by looking at the game, not at the renderer.
 *
 * Compile without -Dmain=game_main: this file owns main().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../source/crafting/crafting.h"
#include "../source/entity/player.h"
#include "../source/extern/icons_data.h"
#include "../source/game.h"
#include "../source/gfx/font.h"
#include "../source/gfx/screen.h"
#include "../source/gfx/3d/render3d.h"
#include "../source/level/levelgen/levelgen.h"
#include "../source/level/level.h"
#include "../source/level/tile/tile.h"
#include "../source/level/tile/tileids.h"
#include "../source/screen/menu.h"
#include "../source/sdlcompat.h"

#include <math.h>

/* Boots the game exactly as game_init() does, then starts a world. */
static void boot(void) {
    SDL_Init(0);

    levelgen_preinit();
    font_pre_init();
    init_resources();
    init_tiles();
    init_menus();
    crafting_init();

    screen_create(&game_screen, WIDTH, HEIGHT, &icons_spritesheet);
    screen_create(&game_lightScreen, WIDTH, HEIGHT, &icons_spritesheet);

    game_reset();
    game_set_menu(mid_TITLE);

    isingame = 1;
    game_reset();
    game_set_menu(null);
}


/*
 * Moves the player to the roomiest square within a few tiles of where they
 * spawned, so a dump taken underground is not a close-up of a wall. A square
 * counts as roomy when it and its four neighbours are all open floor.
 */
static boolean find_open_spot(void) {
    Level* level = game_player->mob.entity.level;
    int startX = game_player->mob.entity.x >> 4;
    int startY = game_player->mob.entity.y >> 4;

    for (int r = 2; r < 40; ++r) {
        for (int a = 0; a < 32; ++a) {
            double ang = a * 3.14159265 / 16.0;
            int tx = startX + (int) (cos(ang) * r);
            int ty = startY + (int) (sin(ang) * r);

            if (tx < 3 || ty < 3 || tx >= level->w - 3 || ty >= level->h - 3) continue;

            boolean open = true;

            for (int dy = -2; dy <= 2 && open; ++dy) {
                for (int dx = -2; dx <= 2 && open; ++dx) {
                    TileID id = (TileID) level->tiles[(tx + dx) + (ty + dy) * level->w];

                    if (id == ROCK || id == HARD_ROCK) open = false;
                }
            }

            if (!open) continue;

            game_player->mob.entity.x = tx * 16 + 8;
            game_player->mob.entity.y = ty * 16 + 8;

            return true;
        }
    }

    return false;
}


/* Writes the 3D picture as 8-bit RGB triples. */
static boolean dump_frame(const char* path) {
    int w = render3d_view_width();
    int h = render3d_view_height();

    FILE* f = fopen(path, "wb");

    if (!f) return false;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint32_t c = render3d_rgb_at(x, y);

            unsigned char rgb[3];
            rgb[0] = (unsigned char) ((c >> 16) & 255);
            rgb[1] = (unsigned char) ((c >> 8) & 255);
            rgb[2] = (unsigned char) (c & 255);

            fwrite(rgb, 1, 3, f);
        }
    }

    fclose(f);

    return true;
}


int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "/tmp/3d";
    int wanted[3] = { 0, -1, 1 };
    const char* names[3] = { "surface", "cave", "sky" };

    boot();

    render3d_set(true);

    if (!render3d_active()) {
        fprintf(stderr, "3D mode did not start\n");
        return 1;
    }

    for (int i = 0; i < 3; ++i) {
        int target = wanted[i];

        /*
         * game_currentLevel is 3 on a fresh world (the surface); the stairs
         * move it by one per step, and game_change_level() is the public way
         * to do the same thing.
         */
        while (game_player->mob.entity.level->depth != target) {
            int here = game_player->mob.entity.level->depth;

            game_change_level(target > here ? 1 : -1);

            if (!find_open_spot()) {
                fprintf(stderr, "no open spot on depth %d\n",
                        game_player->mob.entity.level->depth);
            }
        }

        /* A few ticks so the camera and the player settle. */
        for (int t = 0; t < 8; ++t) {
            player_tick(game_player);
        }

        if (!render3d_frame(&game_screen)) {
            fprintf(stderr, "no frame on depth %d\n", target);
            continue;
        }

        char path[512];
        snprintf(path, sizeof path, "%s/%s.rgb", dir, names[i]);

        if (!dump_frame(path)) {
            fprintf(stderr, "could not write %s\n", path);
        } else {
            fprintf(stderr, "wrote %s (depth %d)\n", path, target);
        }
    }

    render3d_free();

    return 0;
}
