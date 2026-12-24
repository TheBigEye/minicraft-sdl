/*
 * sprite.h - One drawable sprite part.
 *
 * Composite sprites (mobs, furniture, the player) are described as a list
 * of these parts, each pointing at an 8x8 spritesheet tile together with
 * its packed 4-shade colors and its mirror flags.
 *
 * Nothing in the port composes sprites out of these yet; the renderers blit
 * spritesheet tiles directly. SpritePx, below, is what they blit.
 */
#ifndef GFX_SPRITE_H_
#define GFX_SPRITE_H_ 1

#include "../utils/javalang.h"

typedef struct Sprite Sprite;
typedef struct SpritePx SpritePx;


/*
 * Where one 8x8 tile is in a sprite sheet: its column and its row, counted in
 * tiles from the top left corner. Java: Sprite.Px(sheetX, sheetY, ...) in
 * Minicraft Plus and in Aircraft.
 *
 * The original names a tile with one int, `x + y * 32`, and splits it again with
 * `% 32` and `/ 32` where it is drawn. The 32 is the width of its 256 pixel
 * sheet, so column 32 of a wider sheet would be taken for column 0 of the next row
 * and a sheet could never grow to the right. Minicraft Plus keeps the two
 * coordinates apart for that reason, and Aircraft's sheets are wider than 32
 * tiles. Here too: there is no number to wrap, a sheet may have as many columns
 * and rows as its pixels hold, and a plain int is not accepted where a SpritePx
 * is expected, so a stray `x + y * 32` is a compile error.
 *
 * Mirroring stays where Java has it for Screen.render(): in the `bits` argument.
 */
struct SpritePx {
    /* Column and row of the tile in the sheet. */
    int x;
    int y;
};

/* The tile in column x, row y of the sheet. Java: new Px(x, y, ...) */
#define SPRITE(x, y) ((SpritePx) { (x), (y) })

struct Sprite {
    /* Pixel offset of this part inside the composite sprite. */
    int x;
    int y;
    /* Where the tile is in the spritesheet. */
    SpritePx img;
    /* Packed 4-shade color value; see color.h. */
    int col;
    /* Mirror flags: BIT_MIRROR_X and BIT_MIRROR_Y. */
    int bits;
};


/* Constructor: fills in a sprite part description. */
STATIC inline void sprite_create(Sprite* this, int x, int y, SpritePx img, int col, int bits) {
    this->x    = x;
    this->y    = y;
    this->img  = img;
    this->col  = col;
    this->bits = bits;
}

#endif /* GFX_SPRITE_H_ */
