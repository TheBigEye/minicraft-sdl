/*
 * font.c - Text and menu-frame rendering on top of the sprite blitter.
 */
#include "font.h"

#include <string.h>

#include "../utils/utils.h"
#include "color.h"
#include "screen.h"

/* Characters in glyph-sheet order; the first entry is never drawn. */
const char font_chars[] = " "
    " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_"
    "`abcdefghijklmnopqrstuvwxyz{|}~∞ÇÜÉÂÄÀÅÇÊËÈÏÎÌÄÅÉæÆÔÖÒÛÙŸÖÜ¢£¥₧Ƒ"
    "ÁÍÓÚñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀"
    "αβΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
    "абвгдеёжзийклмнопрстуфхцчшщъыьэюяÁÍíÓÚÀÂÈÊËÌÎÏÒÔŒœÙÛÝýŸÃãÕõ";

/*
 * The glyphs are laid out from row 59 of the sheet down, 64 to a row (the sheet
 * is 64 tiles wide). Java gets there by writing `(index) + 30 * 32`, which runs
 * off the end of row 30 into the next row on its own; with the column and the
 * row kept apart, the row a glyph is in has to be worked out.
 */
#define FONT_GLYPHS_PER_ROW 64
#define FONT_FIRST_ROW      59

/* ASCII -> glyph index, filled in by font_pre_init(). */
unsigned short font_charsLookup[600];


/* Fills the reverse lookup table, so drawing needs no linear search. */
PUBLIC void font_pre_init() {
    size_t d = strlen(font_chars);

    for (size_t i = d - 1; i > 0; --i) {
        /*
         * C-only: `char` is signed, so the bytes of a multi-byte UTF-8 glyph name
         * (the ones at 128 and above) used to come out as negative indexes and
         * wrote before the table. Only the ASCII entries are looked up by
         * character, and all of them come before the first non-ASCII one, so
         * their glyph index is still the position in the string.
         */
        unsigned char c = (unsigned char) font_chars[i];

        if (c < 128) font_charsLookup[c] = (unsigned short) i;
    }

    font_charsLookup[0] = 0;
}


/*
 * Draws `msg` at pixel (x, y) in color `col`. The message is upper-cased in
 * place, as in the original, whose sheet only held capitals (this sheet has
 * lowercase glyphs too, which this function never asks for); each character
 * blits the 8x8 glyph at its place in the glyph rows of the sheet. Characters
 * without a glyph are skipped, leaving a blank space.
 */
PUBLIC void font_draw(char* msg, int msgLen, Screen* screen, int x, int y, int col) {
    utils_str_to_upper(msg, msgLen);

    for (int i = 0; i < msgLen; ++i) {
        int ix = font_charsLookup[(unsigned char) msg[i]];

        if (ix > 0) {
            int glyph = ix - 1;

            screen->render(screen, x + (i * 8), y, SPRITE(glyph % FONT_GLYPHS_PER_ROW, FONT_FIRST_ROW + glyph / FONT_GLYPHS_PER_ROW), col, 0);
        }
    }
}


/*
 * Draws the framed panel used by menus and dialogs: the four corner tiles,
 * the edge tiles between them and a flat interior fill, all in the menu's
 * gray palette. The title is then drawn along the top edge.
 * (x0, y0)-(x1, y1) are the tile coordinates of the frame rectangle.
 */
PUBLIC void font_render_frame(Screen* screen, char* title, int titleLength, int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (x == x0 && y == y0) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(2, 3), color_get4(-1, 1, 5, 445), 0);

            } else if (x == x1 && y == y0) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(2, 3), color_get4(-1, 1, 5, 445), 1);

            } else if (x == x0 && y == y1) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(2, 3), color_get4(-1, 1, 5, 445), 2);

            } else if (x == x1 && y == y1) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(2, 3), color_get4(-1, 1, 5, 445), 3);

            } else if (y == y0) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(3, 3), color_get4(-1, 1, 5, 445), 0);

            } else if (y == y1) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(3, 3), color_get4(-1, 1, 5, 445), 2);

            } else if (x == x0) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(4, 3), color_get4(-1, 1, 5, 445), 0);

            } else if (x == x1) {
                screen->render(screen, (x * 8), (y * 8), SPRITE(4, 3), color_get4(-1, 1, 5, 445), 1);

            } else {
                screen->render(screen, (x * 8), (y * 8), SPRITE(4, 3), color_get4(5, 5, 5, 5), 1);
            }
        }
    }

    font_draw(title, titleLength, screen, (x0 * 8) + 8, (y0 * 8), color_get4(5, 5, 5, 550));
}
