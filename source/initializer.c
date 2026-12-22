/*
 * initializer.c - Startup, the window and the main loop (see initializer.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "initializer.h"

#include "crafting/crafting.h"
#include "debug_handler.h"
#include "game.h"
#include "gfx/font.h"
#include "input_handler.h"
#include "item/resource/resource.h"
#include "level/levelgen/level_gen.h"
#include "level/tile/tile.h"
#include "renderer.h"
#include "screen/menu.h"
#include "sdl_compat.h"
#include "sound/sound.h"
#include "updater.h"
#include "utils/utils.h"
#include "version.h"

#if defined(__DJGPP__) && defined(USE_SDL3)
/* The DOS SDL_RunApp wrapper enables DPMI near pointers for VGA/VESA. */
#include <SDL3/SDL_main.h>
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


/* -1 means uncapped; anything at or above 30 caps the frame rate. Java: `MAX_FPS` */
PRIVATE const int INITIALIZER_MAX_FPS = -1;

/* Ticks and frames of the last second. Java: `fra`, `tik` */
PRIVATE int initializer_ticks = 0;
PRIVATE int initializer_frames = 0;


PUBLIC int initializer_get_fps(void) {
    return initializer_frames;
}


PUBLIC int initializer_get_ticks(void) {
    return initializer_ticks;
}


PUBLIC void initializer_init(void) {
    levelgen_preinit();
    font_pre_init();
    resource_init_all();
    tile_init_all();
    menu_init_all();
    crafting_init();
}


PUBLIC boolean initializer_init_video(void) {
    /* Set the video driver hint (compiled in, or SDL_VIDEODRIVER) before SDL_Init. */
    set_video_driver_hint();

    /* Initialize SDL. */
    if (!SDL_INIT_SUCCEEDED(SDL_Init(SDL_INIT_VIDEO))) {
        LOG_ERROR("SDL_Init failed: %s", SDL_GetError());
        print_sdl_video_drivers();
        LOG_ERROR("hint: try SDL_VIDEODRIVER=KMSDRM (SDL2) or fbcon (SDL1)");
        LOG_ERROR("      or export SDL_VIDEODRIVER=... before running.");
        LOG_ERROR("      on headless, embedded or RISC-V systems you may need DRM/KMS or /dev/fb0 in the kernel.");
        return false;
    }

    return true;
}


PUBLIC void initializer_quit(void) {
    SDL_Quit();
}


/* -DLEVELGENTEST, only supported on SDL2 for now. */
#if defined(LEVELGENTEST) && !defined(USE_SDL1)
    PRIVATE int initializer_levelgen_test(void) {
        SDL_Event event;
        SDL_Rect pixel = {0, 0, SCALE, SCALE};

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
            return 0;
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
        return 0;
    }
#endif


/*
 * Creates the window and takes its surface. In SDL1 the "window" is the video
 * surface itself. Returns false, after logging why, when it cannot.
 */
PUBLIC boolean initializer_create_window(void) {
    RendererWindow* window = null;
    SDL_Surface* surface = null;
    int winHeight = HEIGHT * SCALE;
    int winWidth = WIDTH * SCALE;

    #ifdef USE_SDL1
        /* SDL 1.2: SDL_SetVideoMode. */
        window = SDL_SetVideoMode(winWidth, winHeight, 32, SDL_SWSURFACE | SDL_DOUBLEBUF);
        if (!window) {
            LOG_ERROR("failed to set video mode (SDL1): %s", SDL_GetError());
            return false;
        }
        surface = window;   /* In SDL1 the returned surface IS the display surface. */

        SDL_WM_SetCaption("Minicraft " VERSION, null);
    #else
        window = SDL_CREATE_WINDOW("Minicraft " VERSION, winWidth, winHeight, 0);
        if (!window) {
            LOG_ERROR("failed to create window: %s", SDL_GetError());
            return false;
        }

        SDL_SetWindowTitle(window, "Minicraft " VERSION);

        /* The window's surface. */
        surface = SDL_GetWindowSurface(window);
        if (surface == null) {
            LOG_ERROR("failed to get window surface: %s", SDL_GetError());
            return false;
        }
    #endif

    renderer_attach_canvas(window, surface);

    return true;
}


/*
 * Reads what happened to the window since the last pass: input, focus and the
 * request to close.
 */
PRIVATE void initializer_poll_events(void) {
    SDL_Event event;
    SDL_KeyboardEvent* keyEvent = (SDL_KeyboardEvent*) &event;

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
            renderer_request_refresh();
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
                game_quit();
                break;
            default:
                break;
        }
    }
}


PUBLIC int initializer_run(void) {
    unsigned long long int lastTime = utils_get_time_us();
    unsigned long long int lastPrinted = lastTime;
    double unprocessed = 0;

    const double usPerTick = 1000000.0 / 60;

    unsigned long long int nextExceptedFrameRenderTime = 0;
    unsigned long long int now = 0;
    int ticks = 0, frames = 0;
    int ret = 0;

    #if defined(LEVELGENTEST) && !defined(USE_SDL1)
        return initializer_levelgen_test();
    #endif

    game_hasFocus = true;

    while (game_running) {
        /* C-only: whether this pass ran a tick, to decide below if it is worth a frame. */
        boolean ticked = false;

        now = utils_get_time_us();
        unprocessed += (now - lastTime) / usPerTick;

        while (unprocessed >= 1) {
            ++ticks;
            ticked = true;
            updater_tick();
            --unprocessed;
        }

        initializer_poll_events();

        /*
         * C-only: nothing on screen changes between two ticks, so a pass without
         * one gives the CPU back for a millisecond instead of redrawing the same
         * frame. Java's loop does the same with Thread.sleep(2). Without it the
         * loop spun a whole core at thousands of frames per second. A pending
         * surface refresh still draws at once.
         */
        boolean draw = true;

        if (!ticked && !renderer_needs_refresh()) {
            SDL_Delay(1);
            draw = false;
        } else if (INITIALIZER_MAX_FPS >= 30) {
            if (now < nextExceptedFrameRenderTime) {
                draw = false;
            } else {
                nextExceptedFrameRenderTime = now + 1000000 / INITIALIZER_MAX_FPS;
            }
        }

        if (draw) {
            int drawn = renderer_render();

            if (drawn < 0) {
                ret = 1;
                break;
            }

            /* A frame that could not be drawn yet does not count. */
            if (drawn > 0) ++frames;
        }

        if (now - lastPrinted > 1000000) {
            LOG_INFO("%d ticks, %d fps", ticks, frames);

            initializer_ticks = ticks;
            initializer_frames = frames;
            ticks = 0;
            frames = 0;
            lastPrinted = now;
        }

        lastTime = now;
    }

    /* TODO: the saving system. Java backs the game up here when the loop crashes. */

    return ret;
}
