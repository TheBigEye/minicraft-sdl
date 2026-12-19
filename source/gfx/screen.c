/*
 * screen.c - Implementation of the Screen class: the game's blitter.
 *
 * Every pixel goes through render(): tiles, mobs, items and text are all
 * 8x8 spritesheet tiles blitted into a buffer of palette indices, with
 * per-pixel transparency and optional mirroring.
 */
#include <string.h>

#include "screen.h"

#include "../log.h"

#include <stdlib.h>

/* The 4x4 threshold matrix used to screen_dither darkness. */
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
 * Applies the light map (`other`) on top of this screen: wherever the light
 * is low, pixels are dithered to black with an ordered 4x4 pattern, shifted
 * by xa/ya so the screen_dither does not crawl as the camera moves. This is what
 * gives caves their soft darkness.
 */
PUBLIC void screen_overlay(Screen* this, Screen* other, int xa, int ya) {
    int i = 0;
    byte* oPixels = other->pixels;

    for (int y = 0; y < this->h; ++y) {
        const int* ditherRow = screen_dither + ((y + ya) & 3) * 4;

        for (int x = 0; x < this->w; ++x) {
            if (oPixels[i] / 10 <= ditherRow[(x + xa) & 3]) {
                this->pixels[i] = 0;
            }

            ++i;
        }
    }
}


/*
 * Adds a circular light of radius r centred on (x, y) to a light map.
 * Brightness falls off with the square of the distance, and light only ever
 * accumulates: it never lowers a value that is already there.
 */
PUBLIC void screen_render_light(Screen* this, int x, int y, int r) {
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
                int br = 255 - dist * 255 / (r * r);

                if (this->pixels[xx + yy * this->w] < br) {
                    this->pixels[xx + yy * this->w] = br;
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
