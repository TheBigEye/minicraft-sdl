/*
 * color.h - Packed 4-shade color values of the original game.
 *
 * Colors are written as 3- or 4-digit decimal literals where each digit is
 * a shade level 0-5 (for example 445, or 550). GETCOLOR turns one such
 * digit triple into an index of the 216-color palette built at startup, and
 * GETCOLOR4 packs four of those indices, one per sprite shade, into a
 * single 32-bit value. Palette index 255 means "transparent".
 */
#ifndef GFX_COLOR_H_
#define GFX_COLOR_H_ 1

#include "../utils/javalang.h"

/*
 * One shade triple -> palette index; negative input means transparent. The
 * argument is evaluated several times, so pass a constant or a plain
 * variable, never an expression with side effects.
 */
#define GETCOLOR(d) \
    ((d) < 0 ? 255 : (((d) / 100 % 10) * 36 + ((d) / 10 % 10) * 6 + ((d) % 10)))

/*
 * Four shade triples -> the 4 bytes picked by sprite shades 0..3.
 *
 * The shifts are done on unsigned values. GETCOLOR() yields a palette index in
 * 0..255, and shifting 128..255 left by 24 sets the sign bit of a signed int, which
 * is undefined behaviour in C.
 * The unsigned cast makes the packing plain modular arithmetic, and the
 * result converts back to int because every consumer takes one (screen_render()
 * does `colors >> (shade * 8) & 255`, identical either way). The two decimal
 * literals are int and widen on the way in.
 */
#define GETCOLOR4(a, b, c, d)                                \
    ((int) ((unsigned) GETCOLOR(d) << 24)                    \
         | ((unsigned) GETCOLOR(c) << 16)                    \
         | ((unsigned) GETCOLOR(b) << 8)                     \
         | ((unsigned) GETCOLOR(a)))

/* Function form of GETCOLOR, for translation units without the macro. */
PUBLIC int color_get(int d);

/* Function form of GETCOLOR4. */
STATIC inline int color_get4(int a, int b, int c, int d) { return GETCOLOR4(a, b, c, d); }

#endif /* GFX_COLOR_H_ */
