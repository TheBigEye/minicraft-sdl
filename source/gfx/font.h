/*
 * font.h - 8x8 bitmap font and menu frame rendering.
 *
 * Glyphs live in the spritesheet from row 59 down, 64 to a row. font_chars[] maps a glyph
 * index to its ASCII character, and font_charsLookup[] is the reverse table
 * (ASCII -> glyph index), built once by font_pre_init().
 */
#ifndef GFX_FONT_H_
#define GFX_FONT_H_ 1

#include "screen.h"
#include "../utils/javalang.h"

/* Printable characters in spritesheet order; entry 0 is a placeholder. */
extern const char font_chars[];

/* Reverse table: ASCII code -> index in font_chars[] (0 = not drawable). */
extern unsigned short font_charsLookup[600];

/* Builds font_charsLookup[]; called once at startup. */
PUBLIC void font_pre_init();

/* Draws `msg` (upper-cased in place) as 8x8 glyphs at pixel (x, y). */
PUBLIC void font_draw(char* msg, int msgLen, Screen* screen, int x, int y, int col);

/* Draws the bordered panel used by menus, with `title` along its top edge. */
PUBLIC void font_render_frame(Screen* screen, char* title, int titleLength, int x0, int y0, int x1, int y1);

#endif /* GFX_FONT_H_ */
