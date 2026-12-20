/*
 * game.c - Entry point and main loop
 *          (Java: com.mojang.ld22.Game).
 *
 * Owns the fixed 60 Hz tick loop, the SDL window and palette setup, the
 * incremental (dirty-rect) blitter, the HUD and the level stack. main() wires
 * everything together and runs until quit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crafting/crafting.h"
#include "entity/glowworm.h"
#include "entity/player.h"
#include "extern/icons_data.h"
#include "game.h"
#include "gfx/color.h"
#include "gfx/daylight.h"
#include "gfx/font.h"
#include "gfx/3d/render3d.h"
#include "gfx/3d/vignette.h"
#include "gfx/sprite_sheet.h"
#include "input_handler.h"
#include "item/item.h"
#include "item/resource/resource.h"
#include "utils/javalang.h"
#include "level/level.h"
#include "level/levelgen/level_gen.h"
#include "level/tile/tile.h"
#include "log.h"
#include "screen/menu.h"
#include "sound/sound.h"
#include "utils/array_list.h"
#include "utils/utils.h"
#include "version.h"

/* The SDL 1.2 / SDL2 / SDL3 differences are absorbed in one place. */
#include "sdl_compat.h"

#if defined(__DJGPP__) && defined(USE_SDL3)
/* The DOS SDL_RunApp wrapper enables DPMI near pointers for VGA/VESA. */
#include <SDL3/SDL_main.h>
#define DOS_VIEWPORT 1
#endif

/* Also reachable with -DDOS_VIEWPORT, to try the letterboxing on a desktop. */
#ifdef DOS_VIEWPORT
#include "gfx/viewport.h"
#endif


/* Prints the available SDL video drivers, which is what you want to see on
 * embedded, RISC-V or otherwise headless systems. */
PRIVATE void print_sdl_video_drivers(void) {
    #ifdef USE_SDL1
        char driver[32];

        if (SDL_VideoDriverName(driver, sizeof(driver))) {
            LOG_INFO("SDL1 video driver: %s", driver);
        } else {
            LOG_INFO("SDL1 video driver: (unknown)");
        }
    #else
        int num = SDL_GetNumVideoDrivers();

        LOG_INFO("available SDL video drivers (%d):", num);

        if (num <= 0) {
            LOG_INFO("  (none)");
            return;
        }

        for (int i = 0; i < num; ++i) {
            const char* drv = SDL_GetVideoDriver(i);

            LOG_INFO("  %d: %s", i, drv ? drv : "(null)");
        }

        const char* current = SDL_GetCurrentVideoDriver();

        if (current) {
            LOG_INFO("current driver: %s", current);
        }
    #endif
}


/* Sets the video driver hint; it has to run before SDL_Init. */
PRIVATE void set_video_driver_hint(void) {
    const char* driver = null;

    #ifdef USE_FB
        #ifdef USE_SDL1
            driver = "fbcon";   /* SDL1 framebuffer driver, needs /dev/fb0. */
        #else
            driver = "KMSDRM";  /* SDL2 modern framebuffer, needs DRM/KMS. */
        #endif
    #endif

    if (driver) {
        #ifdef USE_SDL1
            /* SDL1: set it through the environment. */
            char env[128];

            snprintf(env, sizeof(env), "SDL_VIDEODRIVER=%s", driver);
            putenv(env);
        #else
            SDL_SET_HINT(SDL_HINT_VIDEODRIVER_NAME, driver);
        #endif

        LOG_INFO("forcing video driver: %s", driver);
    }

    /* The environment overrides the compiled-in choice. */
    const char* env_driver = getenv("SDL_VIDEODRIVER");

    if (env_driver && !driver) {
#ifdef USE_SDL1
        char env[128];

        snprintf(env, sizeof(env), "SDL_VIDEODRIVER=%s", env_driver);
        putenv(env);
#else
        SDL_SET_HINT(SDL_HINT_VIDEODRIVER_NAME, env_driver);
#endif
        LOG_INFO("using SDL_VIDEODRIVER from environment: %s", env_driver);
    }
}


/* --- state --- */

/* Main framebuffer the world and the HUD draw into. */
Screen game_screen;
/* Light map overlaid on the caves, and above ground at night. */
Screen game_lightScreen;

/* Frames and ticks of the last second, for the FPS counter. */
PRIVATE int game_ticks = 0;
PRIVATE int game_frames = 0;

PRIVATE unsigned long game_tickCount = 0;

/* The 6x6x6 colour cube expanded to RGB. */
PRIVATE SDL_Color game_sdlColors[256];

/* Active menu, null while playing. Java: `public Menu menu` */
PRIVATE Menu* game_menu = null;
/* Window has input focus. */
PRIVATE boolean game_hasFocus = false;
/* Depth change requested by the stairs. */
int game_pendingLevelChange = 0;
/* Main loop flag. */
PRIVATE boolean game_running = true;
/* Set once a game has started. */
boolean game_isInGame = false;

/* Ticks since the player was removed. Java: `private int playerDeadTime` */
PRIVATE int game_playerDeadTime = 0;
/* Ticks left before the won menu shows. Java: `private int wonTimer` */
PRIVATE int game_wonTimer = 0;
/* Ticks played this run. */
int game_gameTime = 0;
/* Ticks of the day and night cycle, and the phase they are in. Java: `tickCount`, `dayTime` */
unsigned long game_dayTicks = 0;
int game_dayTime = 0;
/* Index into game_levels. */
PRIVATE int game_currentLevel;
/* Set once the air wizard is down. Java: `private boolean hasWon` */
PRIVATE boolean game_hasWon = false;

/* Sky, surface and three depths. Java: `private Level[] levels` */
PRIVATE Level game_levels[5] = {0};
/* Currently active level. Java: `private Level level` */
PRIVATE Level* game_level = null;
/* The single player. */
Player* game_player = null;

/* -1 means uncapped; anything at or above 30 caps the frame rate. */
PRIVATE const int GAME_MAX_FPS = -1;

/* NOTE: this has to stay an array, or C will place it in read-only memory. */
PRIVATE char CLICK_TO_FOCUS[] = "Click to focus!";


/* The level stack, by index; see game.h. Read-only, for the 3D mode. */
PUBLIC Level* game_levels_get(int index) {
    if (index < 0 || index >= 5) return null;

    if (game_levels[index].tiles == null) return null;

    return &game_levels[index];
}


/*
 * Java: Game.setMenu(Menu). Runs the incoming screen's init hook.
 *
 * The two overloads differ only in how they name the screen: by id, or by
 * the object itself. `game_set_menu()` in game.h picks one from the
 * argument's type.
 */
PUBLIC void game_set_menu_id(MenuId menu) {
    game_menu = menu_get(menu);

    if (game_menu) {
        game_menu->init(game_menu);
    }

    /*
     * The input layer has to know a menu is up: in the first-person view the
     * arrows otherwise keep driving the camera and the player, and the menu
     * gets nothing. See input_set_menu_open().
     */
    input_set_menu_open(game_menu != null);
}


/*
 * `menu` is a Menu*, or a pointer to any screen, since Menu is the first
 * member of all of them. null closes the menus and resumes gameplay.
 */
PUBLIC void game_set_menu_obj(void* menu) {
    game_menu = (Menu*) menu;

    if (game_menu) {
        game_menu->init(game_menu);
    }

    input_set_menu_open(game_menu != null);
}


/*
 * Java: Game.changeLevel(int).
 *
 * Detaches the player, moves to the level `dir` steps away and snaps the
 * position to the tile grid before adding it back.
 */
PUBLIC void game_change_level(int dir) {
    game_level->remove(game_level, &game_player->mob.entity);

    game_currentLevel += dir;
    game_level = game_levels + game_currentLevel;

    game_player->mob.entity.x = (game_player->mob.entity.x >> 4) * 16 + 8;
    game_player->mob.entity.y = (game_player->mob.entity.y >> 4) * 16 + 8;

    game_level->add(game_level, &game_player->mob.entity);
}


/*
 * -DGODMODE: jump straight to another level, no stairs and no transition
 * screen. dir > 0 goes up (toward the sky), dir < 0 goes down; the call is
 * clamped at both ends of the stack so a held key cannot walk off it.
 *
 * Returns true when the level actually changed, so the caller can tell a
 * real jump from a bump against the last floor.
 */
#ifdef GODMODE
PUBLIC boolean game_debug_jump_level(int dir) {
    /* The stack is deepest-first: index 0 is depth -3, index 4 is the sky,
     * so going up means adding. game_change_level() takes the same signed
     * step, which keeps the two in agreement. */
    int next = game_currentLevel + (dir > 0 ? 1 : -1);

    if (next < 0 || next > 4) return false;
    if (game_levels[next].tiles == null) return false;

    game_change_level(next - game_currentLevel);
    return true;
}
#endif /* GODMODE */


/* Java: Game.won(). Starts the three-second win countdown. */
PUBLIC void game_won(void) {
    game_wonTimer = 60 * 3;
    game_hasWon = true;
}


/*
 * Java: Game.resetGame().
 *
 * Frees the old levels and player and, when in game, regenerates the whole
 * five-level stack (sky down to depth 3), respawns the player on the surface
 * and populates every level with mobs.
 */
/*
 * True when the last game_render() produced a first-person frame, so the
 * blitter knows that index 255 on the palette screen means "take the
 * pixel from the 3D buffer" rather than "transparent".
 */
PRIVATE boolean game_3dFrame = false;


PUBLIC void game_reset(void) {
    vignette_reset();
    game_playerDeadTime = 0;
    game_wonTimer = 0;
    game_gameTime = 0;
    game_hasWon = false;

    /*
     * `free` doubles as the liveness flag, so this test is not defensive
     * coding: the levels only exist once game_reset() has run with
     * game_isInGame set, and this function is also called from game_init()
     * while it is still false. On that first call the array is all zeroes,
     * there is nothing to free, and calling through a null `free` would crash.
     * The memset() below keeps the test honest: every level is built after it,
     * so `free` is null exactly when the level is gone.
     */
    for (int i = 0; i < 5; ++i) {
        if (game_levels[i].free) {
            LOG_TRACE("freeing level %d", i);
            game_levels[i].free(game_levels + i);
        }
    }

    if (!game_isInGame) {
        return;
    }

    memset(game_levels, 0, sizeof(game_levels));

    game_currentLevel = 3;

    /* Every run starts at the first tick of a full day. */
    game_dayTicks = 0;
    game_dayTime = 0;

    level_create(game_levels + 4, 128, 128, 1, 0);
    level_create(game_levels + 3, 128, 128, 0, game_levels + 4);
    level_create(game_levels + 2, 128, 128, -1, game_levels + 3);
    level_create(game_levels + 1, 128, 128, -2, game_levels + 2);
    level_create(game_levels + 0, 128, 128, -3, game_levels + 1);

    if (game_player) {
        game_player->mob.entity.free(&game_player->mob.entity);
        delete(game_player);
    }

    game_level = game_levels + game_currentLevel;
    game_player = new(Player);
    player_create(game_player);
    player_find_start_pos(game_player, game_level);

    game_level->add(game_level, &game_player->mob.entity);

    for (int i = 0; i < 5; ++i) {
        game_levels[i].try_spawn(game_levels + i, 5000);
    }
}


/*
 * One-time startup: the subsystem inits, the 6x6x6 colour cube built into
 * the SDL palette, the screens allocated and the title menu opened.
 */
PRIVATE void game_init(void) {
    levelgen_preinit();
    font_pre_init();
    resource_init_all();
    tile_init_all();
    menu_init_all();
    crafting_init();

    int pp = 0;

    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                int rr = r * 255 / 5;
                int gg = g * 255 / 5;
                int bb = b * 255 / 5;
                int mid = (rr * 30 + gg * 59 + bb * 11) / 100;

                int r1 = ((rr + mid * 1) / 2) * 230 / 255 + 10;
                int g1 = ((gg + mid * 1) / 2) * 230 / 255 + 10;
                int b1 = ((bb + mid * 1) / 2) * 230 / 255 + 10;

                game_sdlColors[pp].r = r1;
                game_sdlColors[pp].g = g1;
                game_sdlColors[pp].b = b1;
                ++pp;
            }
        }
    }

    screen_create(&game_screen, WIDTH, HEIGHT, &icons_spritesheet);
    screen_create(&game_lightScreen, WIDTH, HEIGHT, &icons_spritesheet);

    game_reset();
    game_set_menu(MENU_TITLE);
}


/*
 * Java: Game.tick().
 *
 * One simulation step: advances the play time, polls input and either ticks
 * the active menu or the level itself; it also drives the death, win and
 * level-transition state machines.
 */
PRIVATE void game_tick(void) {
    ++game_tickCount;

    if (!game_hasFocus) {
        input_release_all();
    } else {
        if (game_isInGame) {
            if (!game_player->mob.entity.removed && !game_hasWon) {
                ++game_gameTime;
            }
        }

        input_tick();

        if (game_menu) {
            game_menu->tick(game_menu);
        } else {
            /* The day goes on while the game does, and only then. */
            int oldDayTime = game_dayTime;

            ++game_dayTicks;
            game_dayTime = daylight_phase(game_dayTicks);

            /* Dusk brings the glowworms out on the surface, wherever the player is. */
            glowworm_spawn_tick(game_levels + 3, oldDayTime, game_dayTime);

            if (game_player->mob.entity.removed) {
                ++game_playerDeadTime;

                if (game_playerDeadTime > 60) {
                    game_set_menu(MENU_DEAD);
                }
            } else {
                if (game_pendingLevelChange != 0) {
                    game_set_menu(MENU_LEVEL_TRANSITION);
                    game_pendingLevelChange = 0;
                }
            }

            if (game_wonTimer > 0) {
                if (--game_wonTimer == 0) {
                    game_set_menu(MENU_WON);
                }
            }

            /*
             * The first-person mode aims with a free yaw, and the flat
             * game's twelve-pixel probe cannot name every tile the crosshair
             * can be on. The mode takes those swings itself, here, before the
             * level ticks, because the player's own swing runs inside that
             * tick and this is what stops both from happening.
             */
            render3d_aimed_swing();

            game_level->tick(game_level);
            ++tile_tickCount;

            /* Border warning of the 3D view when a hostile mob is close. It only
             * reads the level; it is frozen with the world while a menu is open. */
            if (game_isInGame) {
                vignette_tick(game_level, game_player);
            }
        }
    }
}


/*
 * Java: Game.renderGui().
 *
 * Draws the bottom HUD bar (health, stamina, active item), any active menu
 * and the optional debug overlays.
 */
PRIVATE void game_render_gui(void) {
    /* -DTEST_SHOWPORTALPOS */
    #ifdef TEST_SHOWPORTALPOS
        if (game_isInGame) {
            char hax[64];

            int x = game_player->mob.entity.x >> 4;
            int y = game_player->mob.entity.y >> 4;

            string_format(hax, "P %d %d", x, y);
            font_draw(hax, strlen(hax), &game_screen, 2, 2, color_get4(000, 200, 500, 533));

            int Scnt = 10;

            for (x = 0; x < game_player->mob.entity.level->w; ++x) {
                for (y = 0; y < game_player->mob.entity.level->h; ++y) {
                    if (game_player->mob.entity.level->get_tile(game_player->mob.entity.level, x, y) == tile_tiles[TILE_STAIRS_UP]) {
                        string_format(hax, "U %d %d", x, y);
                        font_draw(hax, strlen(hax), &game_screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                    }

                    if (game_player->mob.entity.level->get_tile(game_player->mob.entity.level, x, y) == tile_tiles[TILE_STAIRS_DOWN]) {
                        string_format(hax, "D %d %d", x, y);
                        font_draw(hax, strlen(hax), &game_screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                    }
                }
            }

            if (game_player->mob.entity.level->depth == 1) {
                for_each(Entity*, e, game_player->mob.entity.level->entities) {

                    if (instanceof(e, ENTITY_AIRWIZARD)) {
                        string_format(hax, "W %d %d", e->x >> 4, e->y >> 4);
                        font_draw(hax, strlen(hax), &game_screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                        break;
                    }
                }
            }
        }
    #endif

    #ifdef FPS_AND_TICKS
        char fpsticks[64];

        string_format(fpsticks, "%dfps %dticks", game_frames, game_ticks);
        font_draw(fpsticks, strlen(fpsticks), &game_screen, 2, 2, color_get4(000, 200, 500, 533));

        /* The phase of the day, 0 to 10. Java: Font.drawTextSprites("time" + dayTime, ...) in debug mode */
        string_format(fpsticks, "time %d", game_dayTime);
        font_draw(fpsticks, strlen(fpsticks), &game_screen, 2, 10, color_get4(000, 200, 500, 533));
    #endif

    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 36; ++x) {
            game_screen.render(&game_screen, x * 8, game_screen.h - 16 + (y * 8), SPRITE(0, 3), color_get4(0, 0, 0, 0), 0);
        }
    }

    if (game_isInGame) {
        /* The HUD: health on top, stamina below it. */
        for (int i = 0; i < 10; ++i) {
            if (i < game_player->mob.health) {
                game_screen.render(&game_screen, i * 8, game_screen.h - 16, SPRITE(0, 3), color_get4(000, 200, 500, 533), 0);
            } else {
                game_screen.render(&game_screen, i * 8, game_screen.h - 16, SPRITE(0, 3), color_get4(000, 100, 000, 000), 0);
            }

            if (game_player->staminaRechargeDelay > 0) {
                if (game_player->staminaRechargeDelay / 4 % 2 == 0) {
                    game_screen.render(&game_screen, i * 8, game_screen.h - 8, SPRITE(1, 3), color_get4(000, 555, 000, 000), 0);
                } else {
                    game_screen.render(&game_screen, i * 8, game_screen.h - 8, SPRITE(1, 3), color_get4(000, 110, 000, 000), 0);
                }
            } else {
                if (i < game_player->stamina) {
                    game_screen.render(&game_screen, i * 8, game_screen.h - 8, SPRITE(1, 3), color_get4(000, 220, 550, 553), 0);
                } else {
                    game_screen.render(&game_screen, i * 8, game_screen.h - 8, SPRITE(1, 3), color_get4(000, 110, 000, 000), 0);
                }
            }
        }

        /* The item the player is holding. Part of the HUD, in both modes. */
        if (game_player->activeItem) {
            item_render_inventory(game_player->activeItem, &game_screen, 10 * 8, game_screen.h - 16);
        }
    }

    if (game_menu) {
        game_menu->render(game_menu, &game_screen);
    }
}


/*
 * Java: Game.renderFocusNagger().
 *
 * Draws the framed, blinking "Click to focus!" prompt shown while the window
 * has no input focus.
 */
PRIVATE void game_render_focus_nagger(void) {
    int c2fLen = strlen(CLICK_TO_FOCUS);
    int xx = (WIDTH - c2fLen * 8) / 2;
    int yy = (HEIGHT - 8) / 2;

    int w = c2fLen;
    int h = 1;

    game_screen.render(&game_screen, xx - 8, yy - 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 0);
    game_screen.render(&game_screen, xx + w * 8, yy - 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 1);
    game_screen.render(&game_screen, xx - 8, yy + 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 2);
    game_screen.render(&game_screen, xx + w * 8, yy + 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 3);

    for (int x = 0; x < w; ++x) {
        game_screen.render(&game_screen, xx + x * 8, yy - 8, SPRITE(3, 3), color_get4(-1, 1, 5, 445), 0);
        game_screen.render(&game_screen, xx + x * 8, yy + 8, SPRITE(3, 3), color_get4(-1, 1, 5, 445), 2);
    }

    for (int y = 0; y < h; ++y) {
        game_screen.render(&game_screen, xx - 8, yy + y * 8, SPRITE(4, 3), color_get4(-1, 1, 5, 445), 0);
        game_screen.render(&game_screen, xx + w * 8, yy + y * 8, SPRITE(4, 3), color_get4(-1, 1, 5, 445), 1);
    }

    if ((game_tickCount / 20) % 2 == 0) {
        font_draw(CLICK_TO_FOCUS, c2fLen, &game_screen, xx, yy, color_get4(5, 333, 333, 333));
    } else {
        font_draw(CLICK_TO_FOCUS, c2fLen, &game_screen, xx, yy, color_get4(5, 555, 555, 555));
    }
}


/*
 * Java: Game.render().
 *
 * Renders one frame: clamps the camera around the player, paints the sky
 * background above ground, then the background, the sprites and the light
 * overlay (in the caves, and above ground from dusk to dawn), and finishes
 * with the GUI.
 */
PRIVATE void game_render(void) {
    game_3dFrame = false;

    if (render3d_frame(&game_screen) && game_isInGame) {
        /*
         * The first-person view has its own 24-bit buffer. Clearing the palette
         * screen to 255, the sheet's transparent index, tells the blitter that
         * those pixels come from render3d_rgb_at(), while the HUD and the menus
         * drawn below stay ordinary palette pixels on top. The 2D world pass is
         * skipped entirely.
         */
        game_screen.clear(&game_screen, 255);
        game_3dFrame = true;
    } else if (game_isInGame) {
        int xScroll = game_player->mob.entity.x - game_screen.w / 2;
        int yScroll = game_player->mob.entity.y - (game_screen.h - 8) / 2;

        xScroll = math_clamp(xScroll, 16, game_level->w * 16 - game_screen.w - 16);
        yScroll = math_clamp(yScroll, 16, game_level->h * 16 - game_screen.h - 16);

        if (game_currentLevel > 3) {
            int col = color_get4(20, 20, 121, 121);

            for (int y = 0; y < 28; ++y) {
                for (int x = 0; x < 38; ++x) {
                    game_screen.render(&game_screen, x * 8 - ((xScroll / 4) & 7), y * 8 - ((yScroll / 4) & 7), SPRITE(0, 6), col, 0);
                }
            }
        }

        game_level->render_background(game_level, &game_screen, xScroll, yScroll);
        game_level->render_sprites(game_level, &game_screen, xScroll, yScroll);

        if (game_currentLevel < 3) {
            /* The caves: always dark, lit by what is in them. */
            game_lightScreen.clear(&game_lightScreen, 0);
            game_level->render_light(game_level, &game_lightScreen, xScroll, yScroll, 0);
            screen_overlay(&game_screen, &game_lightScreen, 0);
        } else if (daylight_is_dark(game_dayTime)) {
            /* Above ground, the same pass, but only from dusk to dawn, and tinted by the hour. */
            game_lightScreen.clear(&game_lightScreen, 0);
            game_level->render_light(game_level, &game_lightScreen, xScroll, yScroll, daylight_extra_radius(game_dayTime));
            screen_overlay(&game_screen, &game_lightScreen, daylight_overlay(game_dayTime));
        }
    }

    game_render_gui();

    if (!game_hasFocus) {
        game_render_focus_nagger();
    }
}


/*
 * Entry point: SDL window and palette setup, then the fixed-timestep loop
 * (60 ticks per second) with event handling and an incremental blit that
 * only updates the pixels changed since the last frame.
 */
PUBLIC int main(int argc, char** argv) {

    (void) argc;
    (void) argv;

    unsigned long long int lastTime = utils_get_time_us();
    unsigned long long int lastPrinted = lastTime;
    double unprocessed = 0;

    const double usPerTick = 1000000.0 / 60;

    unsigned long long int nextExceptedFrameRenderTime = 0;
    unsigned long long int now = 0;
    int ticks = 0, frames = 0;

    /*
     * The last palette index written for each pixel, one byte each: the blit
     * only redraws what changed. 255 is not a colour that is ever stored (a
     * transparent pixel is drawn as 0), so it marks a pixel of the first-person
     * picture, whose colour is in prevRGB.
     */
    byte* prevBuf = null;
    /*
     * The last truecolor value written for each pixel, for the same reason as
     * prevBuf: in the first-person view what changed is a 24-bit colour, not a
     * palette index. C-only: it is only reserved when 3D is first drawn.
     */
    Uint32* prevRGB = null;
    /* Whether the previous frame had a first-person picture in it. */
    boolean prevFrame3d = false;
    int prev_buf_count = 0;   /* game_screen.w * game_screen.h, set later */
    int ret = 0;
    int winHeight = HEIGHT * SCALE;
    int winWidth = WIDTH * SCALE;
    boolean needsFlip = false;
    int flipXMin = 0, flipXMax = 0, flipYMin = 0, flipYMax = 0;
    /* Repaint the whole surface on the first frame and after expose/mode changes. */
    boolean refresh_surface = true;
    boolean full_redraw = false;

    #if !defined(__DJGPP__)
        boolean surface_32bpp = false;
    #endif
        /* The 256 palette indices mapped once for the current surface format. */
        Uint32 mapped_colors[256];

    /* SDL window and surface pointers. */
    #ifdef USE_SDL1
        /* In SDL1 the "window" is the video surface itself. */
        SDL_Surface* window = null;
        SDL_Surface* surface = null;
    #else
        SDL_Window* window = null;
        SDL_Surface* surface = null;
    #endif

    SDL_Event event;
    SDL_KeyboardEvent* keyEvent = (SDL_KeyboardEvent*) &event;
    SDL_Rect pixel = {0, 0, SCALE, SCALE};

    #ifdef DOS_VIEWPORT
        /* DOS exposes a VBE surface whose size can differ from the request. */
        int dos_x[WIDTH + 1], dos_y[HEIGHT + 1];
    #endif

    game_init();

    /* Set the video driver hint (compiled in, or SDL_VIDEODRIVER) before
     * SDL_Init. */
    set_video_driver_hint();

    /* Initialize SDL and create the window. */
    if (!SDL_INIT_SUCCEEDED(SDL_Init(SDL_INIT_VIDEO))) {
        LOG_ERROR("SDL_Init failed: %s", SDL_GetError());
        print_sdl_video_drivers();
        LOG_ERROR("hint: try SDL_VIDEODRIVER=KMSDRM (SDL2) or fbcon (SDL1)");
        LOG_ERROR("      or export SDL_VIDEODRIVER=... before running.");
        LOG_ERROR("      on headless, embedded or RISC-V systems you may need DRM/KMS or /dev/fb0 in the kernel.");
        ret = 1;
        goto QUIT;
    }

    /* Initialize audio (embedded WAVs plus a software mixer). Never fatal:
     * with no audio device the game simply runs silently. */
    sound_init();

    #ifdef USE_SDL1
        /* SDL 1.2: SDL_SetVideoMode. */
        window = SDL_SetVideoMode(winWidth, winHeight, 32, SDL_SWSURFACE | SDL_DOUBLEBUF);
        if (!window) {
            LOG_ERROR("failed to set video mode (SDL1): %s", SDL_GetError());
            ret = 1;
            goto QUIT;
        }
        surface = window;   /* In SDL1 the returned surface IS the display surface. */

        SDL_WM_SetCaption("Minicraft " VERSION, null);
    #else
        window = SDL_CREATE_WINDOW("Minicraft " VERSION, winWidth, winHeight, 0);
        if (!window) {
            LOG_ERROR("failed to create window: %s", SDL_GetError());
            ret = 1;
            goto QUIT;
        }

        SDL_SetWindowTitle(window, "Minicraft " VERSION);

        /* The window's surface. */
        surface = SDL_GetWindowSurface(window);
        if (surface == null) {
            LOG_ERROR("failed to get window surface: %s", SDL_GetError());
            ret = 1;
            goto QUIT;
        }
    #endif

    /*
     * Set the palette, if the window surface has one. The game itself
     * indexes into game_sdlColors and maps to RGB per pixel (see the blit
     * below), so this only matters for the SDL1 code path that can ask the
     * surface to do the translation.
     */
    if (SDL_SURFACE_PALETTE(surface) != null) {
        SDL_SET_PALETTE_COLORS(surface, game_sdlColors, 0, 256);
    }

    /* -DLEVELGENTEST, only supported on SDL2 for now. */
    #if defined(LEVELGENTEST) && !defined(USE_SDL1)
    {
        /*
         * Fills one map cell in the SECOND window, not in the game's own
         * surface: the map goes to genSurface and this is the only thing that
         * draws into it.
         */
        SDL_Surface* genSurface = null;

        #define set_px(x, y, color) {                 \
            pixel.x = (x)*SCALE;                      \
            pixel.y = (y)*SCALE;                      \
            SDL_FILL_RECT(genSurface, &pixel, color); \
        }

        int w = 128;
        int h = 128;

        byte* map;
        byte* data;

        pixel.w = SCALE;
        pixel.h = SCALE;

        levelgen_create_and_validate_top_map(&map, &data, w, h);

        /* A second window shows the generated map. */
        SDL_Window* genWindow = SDL_CREATE_WINDOW("LevelGen Test", w * SCALE, h * SCALE, 0);

        /*
         * The map is drawn on the surface of this second window, so that
         * surface has to be realised before the first rectangle is filled.
         * Fetching it and dropping the result, as this used to do with a
         * genSurface that was never read, left the window empty: the loop
         * painted the map over the game's own window, and
         * SDL_UpdateWindowSurface() then presented a surface nobody had
         * written to.
         */
        genSurface = SDL_GetWindowSurface(genWindow);
        if (!genSurface) {
            LOG_ERROR("failed to get level generator surface: %s", SDL_GetError());
            delete(map);
            delete(data);
            goto QUIT;
        }

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int i = x + y * w;

                if (map[i] == TILE_WATER) set_px(x, y, 0x000080);
                if (map[i] == TILE_GRASS) set_px(x, y, 0x208020);
                if (map[i] == TILE_TUSSOCK) set_px(x, y, 0x1c7020);
                if (map[i] == TILE_ROCK) set_px(x, y, 0xa0a0a0);
                if (map[i] == TILE_DIRT) set_px(x, y, 0x604040);
                if (map[i] == TILE_SAND) set_px(x, y, 0xa0a040);
                if (map[i] == TILE_TREE) set_px(x, y, 0x003000);
                if (map[i] == TILE_LAVA) set_px(x, y, 0xff2020);
                if (map[i] == TILE_CLOUD) set_px(x, y, 0xa0a0a0);
                if (map[i] == TILE_STAIRS_DOWN) set_px(x, y, 0xffffff);
                if (map[i] == TILE_STAIRS_UP) set_px(x, y, 0xffffff);
                if (map[i] == TILE_CLOUD_CACTUS) set_px(x, y, 0xff00ff);
            }
        }

        SDL_UpdateWindowSurface(genWindow);

        while (game_running) {
            while (SDL_PollEvent(&event)) {
                switch (event.type) {
                    case GAME_EV_QUIT: game_running = false; break;
                    default: break;
                }
            }
        }

        #undef set_px

        delete(map);
        delete(data);
        goto QUIT;
    }
    #endif

    /*
     * One entry per screen pixel. The dimensions are checked and the product
     * is validated before it is used as an allocation size: `int * int` is not
     * provably positive, and casting a negative product to size_t trips
     * -Walloc-size-larger-than, which GCC enables by default. level_create()
     * has the longer version of this note.
     */
    if (game_screen.w <= 0 || game_screen.h <= 0) {
        LOG_ERROR("invalid screen size %dx%d", game_screen.w, game_screen.h);
        ret = 1;
        goto QUIT;
    }

    prev_buf_count = game_screen.w * game_screen.h;

    if (prev_buf_count <= 0) {
        LOG_ERROR("%dx%d overflows the screen pixel count",
                  game_screen.w, game_screen.h);
        ret = 1;
        goto QUIT;
    }

    prevBuf = new_array(byte, prev_buf_count);

    if (!prevBuf) {
        LOG_ERROR("failed to allocate prevBuf memory");
        ret = 1;
        goto QUIT;
    }

    /*
     * prevBuf needs no initial value: the first frame, and every frame after the
     * surface was lost, runs with refresh_surface set, which repaints every pixel
     * whatever prevBuf says. (0 is a real colour, so seeding with it would have
     * made every black pixel of the first frame look already drawn and left SDL's
     * uninitialised surface pixels untouched: heap garbage, boot console text, or
     * pure #000000 instead of game_sdlColors[0], ghosting on KMSDRM and
     * framebuffer.)
     */

    game_hasFocus = true;

    while (game_running) {
        /* C-only: whether this pass ran a tick, to decide below if it is worth a frame. */
        boolean ticked = false;

        now = utils_get_time_us();
        unprocessed += (now - lastTime) / usPerTick;

        while (unprocessed >= 1) {
            ++ticks;
            ticked = true;
            game_tick();
            /*
             * The first-person camera and walk advance here, on the
             * fixed sixty-a-second step, so that turning and walking
             * take the same time on every machine. Doing it in the
             * renderer would tie them to the frame rate.
             */
            render3d_tick();
            --unprocessed;
        }

        while (SDL_PollEvent(&event)) {
            /*
             * Focus and surface-lifetime events first, because the three
             * libraries report them in three unrelated ways: SDL1 with an
             * SDL_ACTIVEEVENT / SDL_VIDEOEXPOSE, SDL2 with a window event plus
             * a sub-type, SDL3 with individual events. Only SDL3's fit a
             * switch on event.type. sdl_compat.h folds them into these tests.
             */
            if (GAME_IS_FOCUS_LOST(&event)) {
                game_hasFocus = false;
                input_release_all();
                continue;
            }

            if (GAME_IS_FOCUS_GAINED(&event)) {
                game_hasFocus = true;
                continue;
            }

            if (GAME_NEEDS_SURFACE_REFRESH(&event)) {
                refresh_surface = true;
                continue;
            }

            switch (event.type) {
                case GAME_EV_KEY_UP:
                    input_toggle(GAME_KEYCODE(keyEvent), 0);
                    break;
                case GAME_EV_KEY_DOWN:
                    input_toggle(GAME_KEYCODE(keyEvent), 1);
                    break;
                case GAME_EV_QUIT:
                    game_running = false;
                    break;
                default:
                    break;
            }
        }

        needsFlip = false;
        full_redraw = false;
        flipXMin = surface->w;
        flipXMax = 0;
        flipYMin = surface->h;
        flipYMax = 0;

        /*
         * C-only: nothing on screen changes between two ticks, so a pass without
         * one gives the CPU back for a millisecond instead of redrawing the same
         * frame. Java's loop does the same with Thread.sleep(2). Without it the
         * loop spun a whole core at thousands of frames per second. A pending
         * surface refresh still draws at once.
         */
        if (!ticked && !refresh_surface) {
            SDL_Delay(1);
            goto SKIP_RENDER;
        }

        if (GAME_MAX_FPS >= 30) {
            if (now < nextExceptedFrameRenderTime) {
                goto SKIP_RENDER;
            } else {
                nextExceptedFrameRenderTime = now + 1000000 / GAME_MAX_FPS;
            }
        }

        /*
         * First frame, expose after being covered/minimised, or a mode / VT
         * change (KMSDRM, DOS VBE): re-acquire the surface if SDL invalidated
         * it, remap the palette for its format and reset every prevBuf entry
         * so the whole window is painted and presented, not just the pixels
         * that differ from before the surface was lost.
         */
        if (refresh_surface) {

            #ifndef USE_SDL1
                surface = SDL_GetWindowSurface(window);
            #endif

            if (!surface || surface->w <= 0 || surface->h <= 0) {
                /* Transient while a KMSDRM VT switch has not returned DRM
                 * master yet: retry on the next frame instead of dying. */
                LOG_TRACE("window surface unavailable, retrying: %s", SDL_GetError());
                goto SKIP_RENDER;
            }

            if (SDL_SURFACE_PALETTE(surface) != null) {
                SDL_SET_PALETTE_COLORS(surface, game_sdlColors, 0, 256);
            }

            for (int i = 0; i < 256; ++i) {
                mapped_colors[i] = SDL_MAP_RGB(surface, game_sdlColors[i].r, game_sdlColors[i].g, game_sdlColors[i].b);
            }

            #if !defined(__DJGPP__)
                surface_32bpp = GAME_SURFACE_BPP(surface) == 4 && (surface->pitch & 3) == 0;
            #endif

            #ifdef DOS_VIEWPORT
                /* Clear every pixel, including the VBE letterbox bars and any
                * prior menu contents, then refit the playfield to the surface. */
                Viewport view = viewport_fit(WIDTH, HEIGHT, surface->w, surface->h);
                for (int x = 0; x <= WIDTH; ++x)
                    dos_x[x] = view.x + viewport_edge(x, WIDTH, view.w);

                for (int y = 0; y <= HEIGHT; ++y)
                    dos_y[y] = view.y + viewport_edge(y, HEIGHT, view.h);

                if (!SDL_FILL_RECT(surface, null, SDL_MAP_RGB(surface, 0, 0, 0))) {
                    LOG_ERROR("failed to clear DOS surface: %s", SDL_GetError());
                    ret = 1;
                    goto QUIT;
                }
            #endif

            flipXMin = surface->w;
            flipYMin = surface->h;
            refresh_surface = false;
            full_redraw = true;
        }

        ++frames;
        game_render();

        if (game_3dFrame && !prevRGB) {
            prevRGB = new_array(Uint32, prev_buf_count);

            if (!prevRGB) {
                LOG_ERROR("failed to allocate the 3D colour cache");
                ret = 1;
                goto QUIT;
            }
        }

        for (int y = 0; y < game_screen.h; ++y) {
            const byte* screenRow = game_screen.pixels + y * game_screen.w;
            byte* prevRow = prevBuf + y * game_screen.w;

            /*
             * C-only: a row that is byte for byte the one drawn last time has
             * nothing to repaint, and one memcmp tells so for the whole row. It is
             * not used when the surface was just refreshed, or when this or the
             * previous frame had a first-person picture, whose pixels are compared
             * through prevRGB instead.
             */
            if (!full_redraw && !game_3dFrame && !prevFrame3d
                    && memcmp(screenRow, prevRow, (size_t) game_screen.w) == 0) {
                continue;
            }

            #ifdef DOS_VIEWPORT
                pixel.y = dos_y[y];
                pixel.h = dos_y[y + 1] - pixel.y;
                if (!pixel.h) continue;
            #else
                pixel.y = y * SCALE;
            #endif

            for (int x = 0; x < game_screen.w; ++x) {
                #ifdef DOS_VIEWPORT
                    pixel.x = dos_x[x];
                    pixel.w = dos_x[x + 1] - pixel.x;
                    if (!pixel.w) continue;
                #else
                    pixel.x = x * SCALE;
                #endif

                int index = y * game_screen.w + x;
                int screen_px = screenRow[x];

                /*
                 * In the first-person view the palette screen holds 255
                 * wherever the 3D picture is, and the HUD on top of it is
                 * ordinary palette indices. prevBuf carries 255 for the
                 * former so that both a truecolor change and a switch back
                 * to two dimensions force a repaint of that pixel.
                 */
                boolean pixel_changed;
                Uint32 mapped_color;

                if (game_3dFrame && screen_px == 255
                    && y < render3d_view_height() && x < render3d_view_width()) {
                    uint32_t rgb = vignette_apply_rgb(render3d_rgb_at(x, y), x, y);

                    mapped_color = SDL_MAP_RGB(surface,
                            (int) ((rgb >> 16) & 255u),
                            (int) ((rgb >> 8) & 255u),
                            (int) (rgb & 255u));
                    pixel_changed = full_redraw || prevRow[x] != 255
                                    || prevRGB[index] != mapped_color;
                    prevRGB[index] = mapped_color;
                    prevRow[x] = 255;
                } else {
                    if (screen_px == 255) screen_px = 0;
                    mapped_color = mapped_colors[screen_px];
                    pixel_changed = full_redraw || screen_px != prevRow[x];
                    prevRow[x] = (byte) screen_px;
                }

                if (pixel_changed) {
                    needsFlip = true;

                    int xmin = pixel.x;
                    int xmax = xmin + pixel.w;
                    int ymin = pixel.y;
                    int ymax = ymin + pixel.h;

                    if (xmin < flipXMin) flipXMin = xmin;
                    if (xmax > flipXMax) flipXMax = xmax;
                    if (ymin < flipYMin) flipYMin = ymin;
                    if (ymax > flipYMax) flipYMax = ymax;


                    /*
                     * Framebuffers (DOS VBE, KMSDRM) can expose 24- or 16-bit
                     * surfaces; the direct Uint32 writes below are only valid
                     * on a 32-bpp surface with 4-byte-aligned rows.
                     */
                    #if !defined(__DJGPP__)
                        if (surface_32bpp) {
                            for (int sub_y = 0; sub_y < pixel.h; ++sub_y) {
                                Uint32* row = (Uint32*) ((Uint8*) surface->pixels
                                        + (size_t) (pixel.y + sub_y) * (size_t) surface->pitch) + pixel.x;

                                for (int sub_x = 0; sub_x < pixel.w; ++sub_x) {
                                    row[sub_x] = mapped_color;
                                }
                            }
                        } else
                    #endif
                    {
                        SDL_FILL_RECT(surface, &pixel, mapped_color);
                    }
                }
            }
        }

        prevFrame3d = game_3dFrame;

    SKIP_RENDER:
        /*
         * Present the window surface: the whole window when it was just
         * re-acquired or cleared, otherwise only the rectangle that changed.
         * A failed present (e.g. KMSDRM lost DRM master on a VT switch)
         * leaves the back buffer out of sync with prevBuf, so schedule a
         * full repaint for when the surface becomes usable again.
         */
        if (needsFlip) {
            boolean presented;

            #ifdef USE_SDL1
                /* SDL1: a plain double buffer flip of the whole display. */
                presented = SDL_OP_SUCCEEDED(SDL_Flip(surface));
                (void) full_redraw; /* Only the SDL2/3 path can update part of the window. */
            #else
                if (full_redraw) {
                    presented = SDL_OP_SUCCEEDED(SDL_UpdateWindowSurface(window));
                } else {
                    SDL_Rect updateRect = { flipXMin, flipYMin, flipXMax - flipXMin, flipYMax - flipYMin };

                    presented = SDL_OP_SUCCEEDED(SDL_UpdateWindowSurfaceRects(window, &updateRect, 1));
                }
            #endif

            if (!presented) {
                LOG_TRACE("surface present failed, scheduling full redraw: %s", SDL_GetError());
                refresh_surface = true;
            }
        }

        if (now - lastPrinted > 1000000) {
            LOG_INFO("%d ticks, %d fps", ticks, frames);

            game_ticks = ticks;
            game_frames = frames;
            ticks = 0;
            frames = 0;
            lastPrinted = now;
        }

        lastTime = now;
    }

QUIT:
    delete(prevBuf);
    delete(prevRGB);

    /* Shut SDL down and release everything. */
    sound_quit();
    SDL_Quit();
    crafting_free();
    game_screen.free(&game_screen);
    game_lightScreen.free(&game_lightScreen);

    /*
     * The levels only exist once the game has been entered: while the title
     * menu is up, game_reset() returns before creating them and their free
     * pointer is still null, hence the check.
     */
    /* The 3D mode's buffers and texture cache, if it was ever switched on. */
    render3d_free();

    for (int i = 0; i < 5; ++i) {
        if (game_levels[i].free) {
            game_levels[i].free(game_levels + i);
        }
    }

    if (game_player) {
        game_player->mob.entity.free(&game_player->mob.entity);
        delete(game_player);
    }

    return ret;
}
