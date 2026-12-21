/*
 * screen.h - The Screen class (Java: com.mojang.ld22.gfx.Screen).
 *
 * The game's software drawing surface: a buffer of w*h palette indices, one
 * byte per pixel. Everything (tiles, mobs, items and text) is blitted here
 * from the spritesheet; the finished buffer is expanded to 32-bit color and
 * scaled when it is presented in the SDL window.
 *
 * The struct stays visible in the header because the game holds two screens
 * by value (renderer_screen and renderer_lightScreen), not through pointers.
 *
 * Methods, as in the original:
 *
 *     screen->render(screen, xp, yp, tile, colors, bits);
 *     screen->clear(screen, color);
 */
#ifndef GFX_SCREEN_H_
#define GFX_SCREEN_H_ 1

#include "sprite.h"
#include "sprite_sheet.h"
#include "../utils/javalang.h"

/* Mirror flags accepted by the `bits` argument of render(). */
#define BIT_MIRROR_X 0x01
#define BIT_MIRROR_Y 0x02

/*
 * The 4x4 Bayer threshold matrix, from the dithered darkness of the original's
 * caves. The caves' overlay no longer uses it (see screen_overlay()); the first-person
 * view's border still does. In Java this was a static field of Screen.
 */
extern const int screen_dither[16];

typedef struct Screen Screen;

/* The methods of Screen, declared once: the slots of the struct below take their
 * types from these prototypes (see method() in javalang.h). */
PUBLIC void screen_render(Screen* this, int xp, int yp, SpritePx tile, int colors, int bits);
PUBLIC void screen_clear(Screen* this, int color);
PUBLIC void screen_set_offset(Screen* this, int x, int y);
PUBLIC void screen_overlay(Screen* this, Screen* other, int intens);
PUBLIC void screen_render_light(Screen* this, int x, int y, int r, int intensReduce);
PUBLIC void screen_free(Screen* this);

struct Screen {
    /* --- methods, installed by screen_create() --- */

    /* Blits one 8x8 sprite. Java: render(int, int, int, int, int), with the tile
     * as a SpritePx (column, row) instead of `x + y * 32`. */
    method(screen_render) render;
    /* Fills the whole buffer with one color. Java: clear(int) */
    method(screen_clear) clear;
    /* Moves the camera: every blit is shifted by (-x, -y). Java: setOffset */
    method(screen_set_offset) set_offset;
    /* Applies the light map on top, darkening or tinting what it does not light.
     * Java: overlay(Screen, int, int, int) */
    method(screen_overlay) overlay;
    /* Adds a circular light to the light map, weakened by intensReduce.
     * Java: renderLight(int, int, int, int) */
    method(screen_render_light) render_light;
    /* C destructor: frees the pixel buffer. */
    method(screen_free) free;

    /* --- data --- */

    /* Camera offset subtracted from every blit. */
    int xOffset;
    int yOffset;
    int w;
    int h;
    /* Palette indices, w*h bytes. */
    byte* pixels;
    /* Cached w*h, so the loops do not recompute it. */
    int pixelsSize;
    /* The spritesheet render() blits from. */
    const SpriteSheet* sheet;
};

/* Constructor: allocates the buffer and binds the sheet. Java: Screen(w, h, sheet) */
PUBLIC void screen_create(Screen* this, int w, int h, const SpriteSheet* sheet);


#endif /* GFX_SCREEN_H_ */
