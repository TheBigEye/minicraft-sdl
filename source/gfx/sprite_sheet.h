/*
 * sprite_sheet.h - A packed sprite atlas (Java: com.mojang.ld22.gfx.Screen's
 *                  sheet, which the original loads from a PNG).
 *
 * A sheet's pixels are 2-bit shade indices (0..3) computed at build time
 * from the PNG files in assets/ by scripts/spritesheet2c.py, using the same
 * formula as the Java original: (argb & 0xff) / 64.
 *
 * The data lives in read-only memory, embedded in the binary, hence const.
 */
#ifndef GFX_SPRITE_SHEET_H_
#define GFX_SPRITE_SHEET_H_ 1

#include "../utils/javalang.h"

typedef struct SpriteSheet SpriteSheet;

struct SpriteSheet {
    /* Width and height of the whole sheet, in pixels. */
    int width;
    int height;
    /* One 2-bit shade index per pixel; row-major. */
    const byte* pixels;
};

#endif /* GFX_SPRITE_SHEET_H_ */
