/*
 * renderer.c - Drawing a frame and putting it on the window (see renderer.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "renderer.h"

#include "debug_handler.h"
#include "extern/icons_data.h"
#include "game.h"
#include "gfx/color.h"
#include "gfx/daylight.h"
#include "gfx/font.h"
#include "gfx/3d/render3d.h"
#include "gfx/3d/vignette.h"
#include "gfx/sprite_sheet.h"
#include "initializer.h"
#include "item/item.h"
#include "level/level.h"
#include "level/tile/tile.h"
#include "updater.h"
#include "utils/utils.h"

#ifdef DOS_VIEWPORT
#include "gfx/viewport.h"
#endif


Screen renderer_screen;
Screen renderer_lightScreen;

/* The 6x6x6 colour cube expanded to RGB. */
PRIVATE SDL_Color renderer_colors[256];

/* NOTE: this has to stay an array, or C will place it in read-only memory. */
PRIVATE char CLICK_TO_FOCUS[] = "Click to focus!";

/* The window and its surface: the Canvas of Java, made by the Initializer. */
PRIVATE RendererWindow* renderer_window = null;
PRIVATE SDL_Surface* renderer_surface = null;

/*
 * The last palette index written for each pixel, one byte each: the blit
 * only redraws what changed. 255 is not a colour that is ever stored (a
 * transparent pixel is drawn as 0), so it marks a pixel of the first-person
 * picture, whose colour is in renderer_prevRGB.
 */
PRIVATE byte* renderer_prevBuf = null;

/*
 * The last truecolor value written for each pixel, for the same reason as
 * prevBuf: in the first-person view what changed is a 24-bit colour, not a
 * palette index. Only reserved when 3D is first drawn.
 */
PRIVATE Uint32* renderer_prevRGB = null;

/* Whether the last picture had a first-person view in it, and whether this one has. */
PRIVATE boolean renderer_prevFrame3d = false;
PRIVATE boolean renderer_frame3d = false;

/* The 256 palette indices mapped once for the current surface format. */
PRIVATE Uint32 renderer_mappedColors[256];

/* DOS always paints through SDL_FillSurfaceRect(), so DJGPP has no 32-bit fast path. */
#if !defined(__DJGPP__)
    PRIVATE boolean renderer_surface32bpp = false;
#endif

/* Repaint the whole surface on the next frame: the first one, and after expose/mode changes. */
PRIVATE boolean renderer_refreshSurface = true;

/* This frame repaints everything, and the part of the window that changed. */
PRIVATE boolean renderer_fullRedraw = false;
PRIVATE boolean renderer_needsFlip = false;
PRIVATE int renderer_flipXMin = 0, renderer_flipXMax = 0, renderer_flipYMin = 0, renderer_flipYMax = 0;

#ifdef DOS_VIEWPORT
/* DOS exposes a VBE surface whose size can differ from the request. */
PRIVATE int renderer_dosX[WIDTH + 1], renderer_dosY[HEIGHT + 1];
#endif


PUBLIC boolean renderer_init_screen(void) {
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

                renderer_colors[pp].r = r1;
                renderer_colors[pp].g = g1;
                renderer_colors[pp].b = b1;
                ++pp;
            }
        }
    }

    screen_create(&renderer_screen, WIDTH, HEIGHT, &icons_spritesheet);
    screen_create(&renderer_lightScreen, WIDTH, HEIGHT, &icons_spritesheet);

    /*
     * One entry per screen pixel. The dimensions are checked and the product
     * is validated before it is used as an allocation size: `int * int` is not
     * provably positive, and casting a negative product to size_t trips
     * -Walloc-size-larger-than, which GCC enables by default. level_create()
     * has the longer version of this note.
     */
    if (renderer_screen.w <= 0 || renderer_screen.h <= 0) {
        LOG_ERROR("invalid screen size %dx%d", renderer_screen.w, renderer_screen.h);
        return false;
    }

    int pixelCount = renderer_screen.w * renderer_screen.h;

    if (pixelCount <= 0) {
        LOG_ERROR("%dx%d overflows the screen pixel count", renderer_screen.w, renderer_screen.h);
        return false;
    }

    renderer_prevBuf = new_array(byte, pixelCount);

    if (!renderer_prevBuf) {
        LOG_ERROR("failed to allocate prevBuf memory");
        return false;
    }

    /*
     * prevBuf needs no initial value: the first frame, and every frame after the
     * surface was lost, runs with refreshSurface set, which repaints every pixel
     * whatever prevBuf says. (0 is a real colour, so seeding with it would have
     * made every black pixel of the first frame look already drawn and left SDL's
     * uninitialised surface pixels untouched: heap garbage, boot console text, or
     * pure #000000 instead of colors[0], ghosting on KMSDRM and
     * framebuffer.)
     */

    return true;
}


PUBLIC void renderer_attach_canvas(RendererWindow* window, SDL_Surface* surface) {
    renderer_window = window;
    renderer_surface = surface;

    /*
     * Set the palette, if the window surface has one. The game itself
     * indexes into the colour cube and maps to RGB per pixel (see the blit
     * below), so this only matters for the SDL1 code path that can ask the
     * surface to do the translation.
     */
    if (SDL_SURFACE_PALETTE(renderer_surface) != null) {
        SDL_SET_PALETTE_COLORS(renderer_surface, renderer_colors, 0, 256);
    }
}


PUBLIC void renderer_request_refresh(void) {
    renderer_refreshSurface = true;
}


PUBLIC boolean renderer_needs_refresh(void) {
    return renderer_refreshSurface;
}


/*
 * Draws the framed, blinking "Click to focus!" prompt shown while the window
 * has no input focus. Java: Game.renderFocusNagger()
 */
PRIVATE void renderer_render_focus_nagger(void) {
    Screen* screen = &renderer_screen;
    int c2fLen = strlen(CLICK_TO_FOCUS);
    int xx = (WIDTH - c2fLen * 8) / 2;
    int yy = (HEIGHT - 8) / 2;

    int w = c2fLen;
    int h = 1;

    screen->render(screen, xx - 8, yy - 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 0);
    screen->render(screen, xx + w * 8, yy - 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 1);
    screen->render(screen, xx - 8, yy + 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 2);
    screen->render(screen, xx + w * 8, yy + 8, SPRITE(2, 3), color_get4(-1, 1, 5, 445), 3);

    for (int x = 0; x < w; ++x) {
        screen->render(screen, xx + x * 8, yy - 8, SPRITE(3, 3), color_get4(-1, 1, 5, 445), 0);
        screen->render(screen, xx + x * 8, yy + 8, SPRITE(3, 3), color_get4(-1, 1, 5, 445), 2);
    }

    for (int y = 0; y < h; ++y) {
        screen->render(screen, xx - 8, yy + y * 8, SPRITE(4, 3), color_get4(-1, 1, 5, 445), 0);
        screen->render(screen, xx + w * 8, yy + y * 8, SPRITE(4, 3), color_get4(-1, 1, 5, 445), 1);
    }

    if ((updater_tickCount / 20) % 2 == 0) {
        font_draw(CLICK_TO_FOCUS, c2fLen, screen, xx, yy, color_get4(5, 333, 333, 333));
    } else {
        font_draw(CLICK_TO_FOCUS, c2fLen, screen, xx, yy, color_get4(5, 555, 555, 555));
    }
}


PRIVATE void renderer_render_gui(void) {
    Screen* screen = &renderer_screen;

    /* -DTEST_SHOWPORTALPOS */
    #ifdef TEST_SHOWPORTALPOS
        if (game_isInGame) {
            char hax[64];

            int x = game_player->mob.entity.x >> 4;
            int y = game_player->mob.entity.y >> 4;

            string_format(hax, "P %d %d", x, y);
            font_draw(hax, strlen(hax), screen, 2, 2, color_get4(000, 200, 500, 533));

            int Scnt = 10;

            for (x = 0; x < game_player->mob.entity.level->w; ++x) {
                for (y = 0; y < game_player->mob.entity.level->h; ++y) {
                    if (game_player->mob.entity.level->get_tile(game_player->mob.entity.level, x, y) == tile_tiles[TILE_STAIRS_UP]) {
                        string_format(hax, "U %d %d", x, y);
                        font_draw(hax, strlen(hax), screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                    }

                    if (game_player->mob.entity.level->get_tile(game_player->mob.entity.level, x, y) == tile_tiles[TILE_STAIRS_DOWN]) {
                        string_format(hax, "D %d %d", x, y);
                        font_draw(hax, strlen(hax), screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                    }
                }
            }

            if (game_player->mob.entity.level->depth == 1) {
                for_each(Entity*, e, game_player->mob.entity.level->entities) {

                    if (instanceof(e, ENTITY_AIRWIZARD)) {
                        string_format(hax, "W %d %d", e->x >> 4, e->y >> 4);
                        font_draw(hax, strlen(hax), screen, 2, Scnt, color_get4(000, 200, 500, 533));
                        Scnt += 8;
                        break;
                    }
                }
            }
        }
    #endif

    /* -DFPS_AND_TICKS */
    #ifdef FPS_AND_TICKS
        char fpsticks[64];

        string_format(fpsticks, "%dfps %dticks", initializer_get_fps(), initializer_get_ticks());
        font_draw(fpsticks, strlen(fpsticks), screen, 2, 2, color_get4(000, 200, 500, 533));

        /* The phase of the day, 0 to 10. Java: Font.drawTextSprites("time" + dayTime, ...) in debug mode */
        string_format(fpsticks, "time %d", updater_dayTime);
        font_draw(fpsticks, strlen(fpsticks), screen, 2, 10, color_get4(000, 200, 500, 533));
    #endif

    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 36; ++x) {
            screen->render(screen, x * 8, screen->h - 16 + (y * 8), SPRITE(0, 3), color_get4(0, 0, 0, 0), 0);
        }
    }

    if (game_isInGame) {
        /* The HUD: health on top, stamina below it. */
        for (int i = 0; i < 10; ++i) {
            if (i < game_player->mob.health) {
                screen->render(screen, i * 8, screen->h - 16, SPRITE(0, 3), color_get4(000, 200, 500, 533), 0);
            } else {
                screen->render(screen, i * 8, screen->h - 16, SPRITE(0, 3), color_get4(000, 100, 000, 000), 0);
            }

            if (game_player->staminaRechargeDelay > 0) {
                if (game_player->staminaRechargeDelay / 4 % 2 == 0) {
                    screen->render(screen, i * 8, screen->h - 8, SPRITE(1, 3), color_get4(000, 555, 000, 000), 0);
                } else {
                    screen->render(screen, i * 8, screen->h - 8, SPRITE(1, 3), color_get4(000, 110, 000, 000), 0);
                }
            } else {
                if (i < game_player->stamina) {
                    screen->render(screen, i * 8, screen->h - 8, SPRITE(1, 3), color_get4(000, 220, 550, 553), 0);
                } else {
                    screen->render(screen, i * 8, screen->h - 8, SPRITE(1, 3), color_get4(000, 110, 000, 000), 0);
                }
            }
        }

        /* The item the player is holding. Part of the HUD, in both modes. */
        if (game_player->activeItem) {
            item_render_inventory(game_player->activeItem, screen, 10 * 8, screen->h - 16);
        }
    }

    if (game_menu) {
        game_menu->render(game_menu, screen);
    }
}


/*
 * Draws the world: the flat view, or the first-person one when F7 has it on, and
 * the light overlay that the caves and the night need. Returns true when the
 * world went to the first-person buffer, which is not part of the screen: its
 * pixels are the ones left at index 255 (see render3d.h), and the blit fetches
 * them from there. Java: the first half of Game.render()
 */
PRIVATE boolean renderer_render_level(void) {
    Screen* screen = &renderer_screen;
    Screen* lightScreen = &renderer_lightScreen;
    boolean firstPerson = false;

    if (render3d_frame(screen) && game_isInGame) {
        /*
         * The first-person view has its own 24-bit buffer. Clearing the palette
         * screen to 255, the sheet's transparent index, tells the blitter that
         * those pixels come from render3d_rgb_at(), while the HUD and the menus
         * drawn below stay ordinary palette pixels on top. The 2D world pass is
         * skipped entirely.
         */
        screen->clear(screen, 255);
        firstPerson = true;

    } else if (game_isInGame) {
        int xScroll = game_player->mob.entity.x - screen->w / 2;
        int yScroll = game_player->mob.entity.y - (screen->h - 8) / 2;

        xScroll = math_clamp(xScroll, 16, game_level->w * 16 - screen->w - 16);
        yScroll = math_clamp(yScroll, 16, game_level->h * 16 - screen->h - 16);

        if (game_currentLevel > GAME_SURFACE) {
            int col = color_get4(20, 20, 121, 121);

            for (int y = 0; y < 28; ++y) {
                for (int x = 0; x < 38; ++x) {
                    screen->render(screen, x * 8 - ((xScroll / 4) & 7), y * 8 - ((yScroll / 4) & 7), SPRITE(0, 6), col, 0);
                }
            }
        }

        game_level->render_background(game_level, screen, xScroll, yScroll);
        game_level->render_sprites(game_level, screen, xScroll, yScroll);

        if (game_currentLevel < GAME_SURFACE) {
            /* The caves: always dark, lit by what is in them. */
            lightScreen->clear(lightScreen, 0);
            game_level->render_light(game_level, lightScreen, xScroll, yScroll, 0);
            screen_overlay(screen, lightScreen, 0);

        } else if (daylight_is_dark(updater_dayTime)) {
            /* Above ground, the same pass, but only from dusk to dawn, and tinted by the hour. */
            lightScreen->clear(lightScreen, 0);
            game_level->render_light(game_level, lightScreen, xScroll, yScroll, daylight_extra_radius(updater_dayTime));
            screen_overlay(screen, lightScreen, daylight_overlay(updater_dayTime));
        }
    }

    return firstPerson;
}


/*
 * First frame, expose after being covered/minimised, or a mode / VT
 * change (KMSDRM, DOS VBE): re-acquire the surface if SDL invalidated
 * it, remap the palette for its format and make the whole window be painted and
 * presented, not just the pixels that differ from before the surface was lost.
 *
 * Returns 1 when it is ready to draw, 0 when the surface is not there yet (try
 * again on the next frame) and -1 when it cannot go on.
 */
PRIVATE int renderer_refresh_surface(void) {

    #ifndef USE_SDL1
        renderer_surface = SDL_GetWindowSurface(renderer_window);
    #endif

    SDL_Surface* surface = renderer_surface;

    if (!surface || surface->w <= 0 || surface->h <= 0) {
        /* Transient while a KMSDRM VT switch has not returned DRM
         * master yet: retry on the next frame instead of dying. */
        LOG_TRACE("window surface unavailable, retrying: %s", SDL_GetError());
        return 0;
    }

    if (SDL_SURFACE_PALETTE(surface) != null) {
        SDL_SET_PALETTE_COLORS(surface, renderer_colors, 0, 256);
    }

    for (int i = 0; i < 256; ++i) {
        renderer_mappedColors[i] = SDL_MAP_RGB(surface, renderer_colors[i].r, renderer_colors[i].g, renderer_colors[i].b);
    }

    #if !defined(__DJGPP__)
        renderer_surface32bpp = GAME_SURFACE_BPP(surface) == 4 && (surface->pitch & 3) == 0;
    #endif

    /* -DDOS_VIEWPORT */
    #ifdef DOS_VIEWPORT
        /* Clear every pixel, including the VBE letterbox bars and any
        * prior menu contents, then refit the playfield to the surface. */
        Viewport view = viewport_fit(WIDTH, HEIGHT, surface->w, surface->h);
        for (int x = 0; x <= WIDTH; ++x)
            renderer_dosX[x] = view.x + viewport_edge(x, WIDTH, view.w);

        for (int y = 0; y <= HEIGHT; ++y)
            renderer_dosY[y] = view.y + viewport_edge(y, HEIGHT, view.h);

        if (!SDL_FILL_RECT(surface, null, SDL_MAP_RGB(surface, 0, 0, 0))) {
            LOG_ERROR("failed to clear DOS surface: %s", SDL_GetError());
            return -1;
        }
    #endif

    renderer_flipXMin = surface->w;
    renderer_flipYMin = surface->h;
    renderer_refreshSurface = false;
    renderer_fullRedraw = true;

    return 1;
}


/*
 * Copies the screen to the window surface, only the pixels that changed since the
 * last frame, and records which rectangle of the window that touched.
 */
PRIVATE void renderer_blit(void) {
    SDL_Surface* surface = renderer_surface;
    byte* prevBuf = renderer_prevBuf;
    Uint32* prevRGB = renderer_prevRGB;
    boolean prevFrame3d = renderer_prevFrame3d;
    boolean fullRedraw = renderer_fullRedraw;
    SDL_Rect pixel = {0, 0, SCALE, SCALE};

    for (int y = 0; y < renderer_screen.h; ++y) {
        const byte* screenRow = renderer_screen.pixels + y * renderer_screen.w;
        byte* prevRow = prevBuf + y * renderer_screen.w;

        /*
         * C-only: a row that is byte for byte the one drawn last time has
         * nothing to repaint, and one memcmp tells so for the whole row. It is
         * not used when the surface was just refreshed, or when this or the
         * previous frame had a first-person picture, whose pixels are compared
         * through prevRGB instead.
         */
        if (!fullRedraw && !renderer_frame3d && !prevFrame3d
                && memcmp(screenRow, prevRow, (size_t) renderer_screen.w) == 0) {
            continue;
        }

        #ifdef DOS_VIEWPORT
            pixel.y = renderer_dosY[y];
            pixel.h = renderer_dosY[y + 1] - pixel.y;
            if (!pixel.h) continue;
        #else
            pixel.y = y * SCALE;
        #endif

        for (int x = 0; x < renderer_screen.w; ++x) {
            #ifdef DOS_VIEWPORT
                pixel.x = renderer_dosX[x];
                pixel.w = renderer_dosX[x + 1] - pixel.x;
                if (!pixel.w) continue;
            #else
                pixel.x = x * SCALE;
            #endif

            int index = y * renderer_screen.w + x;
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

            if (renderer_frame3d && screen_px == 255
                && y < render3d_view_height() && x < render3d_view_width()) {
                uint32_t rgb = vignette_apply_rgb(render3d_rgb_at(x, y), x, y);

                mapped_color = SDL_MAP_RGB(
                    surface,
                    (int) ((rgb >> 16) & 255u),
                    (int) ((rgb >> 8) & 255u),
                    (int) (rgb & 255u)
                );

                pixel_changed = fullRedraw || prevRow[x] != 255 || prevRGB[index] != mapped_color;
                prevRGB[index] = mapped_color;
                prevRow[x] = 255;

            } else {
                if (screen_px == 255) screen_px = 0;
                mapped_color = renderer_mappedColors[screen_px];
                pixel_changed = fullRedraw || screen_px != prevRow[x];
                prevRow[x] = (byte) screen_px;
            }

            if (pixel_changed) {
                renderer_needsFlip = true;

                int xmin = pixel.x;
                int xmax = xmin + pixel.w;
                int ymin = pixel.y;
                int ymax = ymin + pixel.h;

                if (xmin < renderer_flipXMin) renderer_flipXMin = xmin;
                if (xmax > renderer_flipXMax) renderer_flipXMax = xmax;
                if (ymin < renderer_flipYMin) renderer_flipYMin = ymin;
                if (ymax > renderer_flipYMax) renderer_flipYMax = ymax;


                /*
                 * Framebuffers (DOS VBE, KMSDRM) can expose 24- or 16-bit
                 * surfaces; the direct Uint32 writes below are only valid
                 * on a 32-bpp surface with 4-byte-aligned rows.
                 */
                #if !defined(__DJGPP__)
                    if (renderer_surface32bpp) {
                        for (int sub_y = 0; sub_y < pixel.h; ++sub_y) {
                            Uint32* row = (Uint32*) ((Uint8*) surface->pixels + (size_t) (pixel.y + sub_y) * (size_t) surface->pitch) + pixel.x;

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

    renderer_prevFrame3d = renderer_frame3d;
}


/*
 * Present the window surface: the whole window when it was just
 * re-acquired or cleared, otherwise only the rectangle that changed.
 * A failed present (e.g. KMSDRM lost DRM master on a VT switch)
 * leaves the back buffer out of sync with prevBuf, so schedule a
 * full repaint for when the surface becomes usable again.
 */
PRIVATE void renderer_present(void) {
    boolean presented;

    #ifdef USE_SDL1
        /* SDL1: a plain double buffer flip of the whole display. */
        presented = SDL_OP_SUCCEEDED(SDL_Flip(renderer_surface));
        (void) renderer_fullRedraw; /* Only the SDL2/3 path can update part of the window. */
    #else
        if (renderer_fullRedraw) {
            presented = SDL_OP_SUCCEEDED(SDL_UpdateWindowSurface(renderer_window));
        } else {
            SDL_Rect updateRect = {
                renderer_flipXMin, renderer_flipYMin,
                renderer_flipXMax - renderer_flipXMin, renderer_flipYMax - renderer_flipYMin
            };

            presented = SDL_OP_SUCCEEDED(SDL_UpdateWindowSurfaceRects(renderer_window, &updateRect, 1));
        }
    #endif

    if (!presented) {
        LOG_TRACE("surface present failed, scheduling full redraw: %s", SDL_GetError());
        renderer_refreshSurface = true;
    }
}


/*
 * Draws the world, the HUD, the menu and the focus prompt into the palette
 * screen. Java: Game.render()
 */
PRIVATE void renderer_draw_screen(void) {
    renderer_frame3d = renderer_render_level();

    renderer_render_gui();

    if (!game_hasFocus) {
        renderer_render_focus_nagger();
    }
}


PUBLIC int renderer_render(void) {
    renderer_needsFlip = false;
    renderer_fullRedraw = false;

    if (renderer_surface) {
        renderer_flipXMin = renderer_surface->w;
        renderer_flipXMax = 0;
        renderer_flipYMin = renderer_surface->h;
        renderer_flipYMax = 0;
    }

    if (renderer_refreshSurface) {
        int ready = renderer_refresh_surface();

        if (ready <= 0) return ready;
    }

    renderer_draw_screen();

    if (renderer_frame3d && !renderer_prevRGB) {
        renderer_prevRGB = new_array(Uint32, renderer_screen.w * renderer_screen.h);

        if (!renderer_prevRGB) {
            LOG_ERROR("failed to allocate the 3D colour cache");
            return -1;
        }
    }

    renderer_blit();

    if (renderer_needsFlip) {
        renderer_present();
    }

    return 1;
}


PUBLIC void renderer_free(void) {
    delete(renderer_prevBuf);
    delete(renderer_prevRGB);
    renderer_prevBuf = null;
    renderer_prevRGB = null;

    renderer_screen.free(&renderer_screen);
    renderer_lightScreen.free(&renderer_lightScreen);
}
