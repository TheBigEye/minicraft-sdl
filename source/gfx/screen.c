/*
 * screen.c - Implementation of the Screen class: the game's blitter.
 *
 * Every pixel goes through render(): tiles, mobs, items and text are all
 * 8x8 spritesheet tiles blitted into a buffer of palette indices, with
 * per-pixel transparency and optional mirroring.
 */
#include <string.h>

#include "screen.h"

#include "../debug_handler.h"
#include "daylight.h"

#include <stdlib.h>

/* The 4x4 threshold matrix of the first-person view's border (vignette.c). */
const int screen_dither[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};


/* Constructor: installs the methods, allocates the buffer and clears it. */
PUBLIC void screen_create(Screen* this, int w, int h, const SpriteSheet* sheet) {
    /*
     * The pixel buffer is w * h bytes. The dimensions are checked first:
     * `int * int` is not provably positive, and casting a negative product
     * to size_t trips the -Walloc-size-larger-than= that GCC enables by
     * default. See level_create() for the longer version of this note.
     */
    if (w <= 0 || h <= 0) {
        LOG_ERROR("screen_create: invalid dimensions %dx%d", w, h);
        return;
    }

    int pixels_count = w * h;

    if (pixels_count <= 0) {
        LOG_ERROR("screen_create: %dx%d overflows the pixel count", w, h);
        return;
    }

    implement_all(this, screen, render, clear, set_offset, overlay, render_light, free);

    this->sheet = sheet;
    this->w     = w;
    this->h     = h;

    this->pixels = new_array(byte, pixels_count);

    this->pixelsSize = pixels_count;
    this->xOffset    = 0;
    this->yOffset    = 0;
}


/*
 * Blits one sprite.
 *
 * `bits` may carry BIT_MIRROR_X / BIT_MIRROR_Y to flip the sprite. Each
 * spritesheet pixel is a 2-bit shade (0..3) that selects one of the four
 * palette bytes packed into `colors`; shade 255 is transparent and leaves
 * the destination alone. Pixels falling outside the screen are dropped.
 */
PUBLIC void screen_render(Screen* this, int xp, int yp, SpritePx tile, int colors, int bits) {
    xp -= this->xOffset;
    yp -= this->yOffset;

    boolean mirrorX = bits & BIT_MIRROR_X;
    boolean mirrorY = bits & BIT_MIRROR_Y;

    /* The part of the 8x8 sprite that lands inside the screen, clipped once. */
    int x0 = math_max(0, -xp);
    int x1 = math_min(8, this->w - xp);
    int y0 = math_max(0, -yp);
    int y1 = math_min(8, this->h - yp);

    if (x0 >= x1 || y0 >= y1) return;

    /* The four colours of the sprite, one per tone of the sheet (0-3). */
    byte palette[4] = {
        (byte) (colors & 255), (byte) ((colors >> 8) & 255),
        (byte) ((colors >> 16) & 255), (byte) ((colors >> 24) & 255)
    };

    /*
     * Where the tile starts in the sheet's pixels. Java reads whatever its
     * arithmetic gives; a tile outside the sheet draws nothing here instead of
     * reading past the end of the pixels. The offset is a size_t, so a large
     * sheet cannot overflow it.
     */
    int sheetWidth = this->sheet->width;

    if (tile.x < 0 || tile.y < 0 || tile.x >= sheetWidth / 8 || tile.y >= this->sheet->height / 8) return;

    const byte* sheetPixels = this->sheet->pixels + (size_t) tile.y * 8 * (size_t) sheetWidth + (size_t) tile.x * 8;

    for (int y = y0; y < y1; ++y) {
        const byte* row = sheetPixels + (mirrorY ? 7 - y : y) * sheetWidth;
        byte* out = this->pixels + (y + yp) * this->w + xp;

        for (int x = x0; x < x1; ++x) {
            byte col = palette[row[mirrorX ? 7 - x : x] & 3];

            if (col < 255) out[x] = col;
        }
    }
}


/* Fills the whole buffer with the low byte of `color`, a palette index. */
PUBLIC void screen_clear(Screen* this, int color) {
    memset(this->pixels, color & 255, (size_t) this->pixelsSize);
}


/* Sets the camera offset that is subtracted from every blit. */
PUBLIC void screen_set_offset(Screen* this, int x, int y) {
    this->xOffset = x;
    this->yOffset = y;
}


/*
 * The shades that one tint code gives every palette colour, by how dark the light
 * map is at the pixel: shadeLut[darkness][colour] is the colour darkened.
 * Rebuilt only when the code changes, which is a few times in a whole day.
 *
 * C-only: Java works the three channels of every pixel out again for every
 * frame (Color.createShadowCol). The answer depends on nothing but the colour
 * and the six levels of darkness, so it is looked up in a table of 6 x 256 bytes.
 */
PRIVATE byte screen_shadeLut[6][256];
PRIVATE int  screen_shadeLutCode = -100;   /* no code built yet */

/* Palette index -> darkened palette index, taking `rr`, `gg` and `bb` shades off each channel. */
PRIVATE byte screen_shade(int col, int rr, int gg, int bb) {
    if (col >= 216) return (byte) col;   /* not a colour of the cube: 255, transparent */

    int r = col / 36;
    int g = (col - r * 36) / 6;
    int b = col - r * 36 - g * 6;

    r -= rr;
    g -= gg;
    b -= bb;

    if (r < 0) r = 0;
    if (g < 0) g = 0;
    if (b < 0) b = 0;

    return (byte) (r * 36 + g * 6 + b);
}

PRIVATE void screen_build_shade_lut(int intens) {
    for (int dark = 0; dark < 6; ++dark) {
        int rr, gg, bb;

        if (intens == 0) {
            /* The caves: red is held back one shade behind green and blue, so what is
             * barely lit keeps a warm, torch-like colour. */
            rr = dark > 0 ? dark - 1 : 0;
            gg = dark;
            bb = dark;
        } else {
            int rc = daylight_tint_cap(intens, 0);
            int gc = daylight_tint_cap(intens, 1);
            int bc = daylight_tint_cap(intens, 2);

            rr = dark < rc ? dark : rc;
            gg = dark < gc ? dark : gc;
            bb = dark < bc ? dark : bc;
        }

        for (int col = 0; col < 256; ++col) {
            screen_shadeLut[dark][col] = screen_shade(col, rr, gg, bb);
        }
    }

    screen_shadeLutCode = intens;
}


/*
 * Applies the light map (`other`) on top of this screen: the darker the map is at a
 * pixel, the more shades come off the colour there, so light fades out smoothly
 * instead of cutting to black. Java: Screen.overlay(Screen, int, int, int) of
 * Minicraft Delux.
 *
 * `intens` says what the dark means:
 *
 *   0       a cave: a pixel the map never lit is black, and the rest lose one
 *           shade of red per step of darkness and one of green and blue
 *   others  the night's tints (see daylight.h): nothing goes black, and each
 *           channel gives up shades only up to its cap. Codes 1 to 3 are dusk,
 *           -5 to -1 are the night
 */
PUBLIC void screen_overlay(Screen* this, Screen* other, int intens) {
    if (screen_shadeLutCode != intens) screen_build_shade_lut(intens);

    const byte* oPixels = other->pixels;
    int count = this->w * this->h;

    for (int i = 0; i < count; ++i) {
        int light = oPixels[i];

        if (intens == 0 && light == 0) {
            this->pixels[i] = 0;
        } else {
            this->pixels[i] = screen_shadeLut[(255 - light) / 51][this->pixels[i]];
        }
    }
}


/*
 * Adds a circular light of radius r centred on (x, y) to a light map.
 * Brightness falls off with the square of the distance, minus `intensReduce`
 * (0 for a light at full strength, up to 255 for one that is barely there), and
 * light only ever accumulates: it never lowers a value that is already there.
 * Java: Screen.renderLight(int, int, int, int) of Minicraft Delux.
 */
PUBLIC void screen_render_light(Screen* this, int x, int y, int r, int intensReduce) {
    x -= this->xOffset;
    y -= this->yOffset;

    int x0 = x - r;
    int x1 = x + r;
    int y0 = y - r;
    int y1 = y + r;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > this->w) x1 = this->w;
    if (y1 > this->h) y1 = this->h;

    for (int yy = y0; yy < y1; ++yy) {
        int yd = yy - y;
        yd = yd * yd;

        for (int xx = x0; xx < x1; ++xx) {
            int xd   = xx - x;
            int dist = xd * xd + yd;

            if (dist <= r * r) {
                int br = 255 - dist * 255 / (r * r) - intensReduce;

                if (this->pixels[xx + yy * this->w] < br) {
                    this->pixels[xx + yy * this->w] = (byte) br;
                }
            }
        }
    }
}


/* Destructor: frees the pixel buffer. The struct itself belongs to the caller. */
/*
 * Releases the pixel buffer and clears the pointer.
 *
 * Clearing it matters: the screen struct lives as long as whatever owns it (the
 * two global screens live for the whole process), and a freed-but-set pointer is
 * how a use-after-free starts. A second screen_free() on a cleared screen is a
 * no-op.
 */
PUBLIC void screen_free(Screen* this) {
    delete(this->pixels);
    this->pixels = null;
    this->pixelsSize = 0;
}
