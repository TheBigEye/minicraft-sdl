/*
 * title_menu.c - The title screen
 *                (Java: com.mojang.ld22.screen.TitleMenu).
 */
#include "title_menu.h"

#include <stdio.h>
#include <string.h>

#include "../game.h"
#include "../world.h"
#include "../gfx/color.h"
#include "../gfx/font.h"
#include "../gfx/sprite_sheet.h"
#include "../input_handler.h"
#include "../utils/javalang.h"
#include "../debug_handler.h"
#include "../sound/sound.h"
#include "about_menu.h"
#include "instructions_menu.h"
#include "../version.h"
#include "menu.h"


/* Java: `private static final String[] options`. Arrays, not literals: font_draw() uppercases them in place. */
PRIVATE char options[][16] = {"Start game", "How to play", "About"};

PRIVATE char small_help_msg[] = "(Arrow keys, X and C)";
PRIVATE char small_version[] = VERSION;

TitleMenu titlemenu;


/* Java: new TitleMenu(). Installs the methods and starts on the first row. */
PUBLIC void titlemenu_create(TitleMenu* this) {
    this->selected = 0;

    override_all(this->menu, titlemenu, tick, render);
    this->menu.init = titlemenu_init;
}


/* Java: TitleMenu.init() */
PUBLIC void titlemenu_init(Menu* this) {
    (void) this;

    LOG_TRACE("title menu initialized");
}


/*
 * Java: TitleMenu.render(Screen).
 *
 * Draws the logo band, the options in a frame (a sword marks the selection)
 * and the controls hint.
 */
PUBLIC OVERRIDE void titlemenu_render(Menu* this, Screen* screen) {
    TitleMenu* title = (TitleMenu*) this;

    screen->clear(screen, 0);

    int h = 4;
    int w = 39;
    int yo = 24;
    int xo = (screen->w - (w - 13) * 8) / 2;

    int titleColor = color_get4(0, 10, 131, 551);

    // Sprite x in the sheet is 13,
    // Sprite y in the sheet is 0,
    // Sprite width is 26,
    // Sprite height is 4,
    // every sprite is 8x8 pixels, so the logo is (26 * 8) x (4 * 8) pixels.
    // xo and yo are the position on the screen where the logo will be drawn.

    for (int y = 0; y < h; ++y) {
        for (int x = 13; x < w; ++x) {
            screen->render(screen, xo + (x - 13) * 8, yo + y * 8, SPRITE(x, y + 0), titleColor, 0);
        }
    }

    int count = (int) (sizeof(options) / sizeof(options[0]));

    /* The frame of the inventory with a white border, placed by pixel and one row taller per option. */
    int columns = 16;
    int rows = count + 2;
    int frameX = (screen->w - columns * 8) / 2;
    int frameY = 67;

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            boolean side = x == 0 || x == columns - 1;
            boolean edge = y == 0 || y == rows - 1;

            SpritePx sprite = side && edge ? SPRITE(2, 3) : edge ? SPRITE(3, 3) : SPRITE(4, 3);
            int col = side || edge ? color_get4(-1, 1, 5, 555) : color_get4(5, 5, 5, 5);
            int flip = (x == columns - 1 ? 1 : 0) | (y == rows - 1 ? 2 : 0);

            screen->render(screen, frameX + x * 8, frameY + y * 8, sprite, col, flip);
        }
    }

    for (int i = 0; i < count; ++i) {
        int length = (int) strlen(options[i]);
        int x = (screen->w - length * 8) / 2;
        int y = frameY + 8 + i * 8;

        int col = color_get4(-1, 222, 222, 222);
        int shadow = color_get4(-1, 2, 2, 2);

        if (i == title->selected) {
            col = color_get4(-1, 555, 555, 555);
            shadow = color_get4(-1, 3, 3, 3);

            /* The sword (the tool sprite, in blue) sits against the selected name. */
            screen->render(screen, x - 8, y, SPRITE(2, 18), color_get4(-1, 100, 321, 45), 0);
        }

        /* The shadow is the same text, one pixel down and right, underneath. */
        font_draw(options[i], length, screen, x + 1, y + 1, shadow);
        font_draw(options[i], length, screen, x, y, col);
    }

    font_draw(small_help_msg, strlen(small_help_msg), screen, 0, screen->h - 8, color_get4(0, 111, 111, 111));

    font_draw(small_version, strlen(small_version), screen, screen->w - strlen(small_version) * 8, screen->h - 8, color_get4(0, 111, 111, 111));

    LOG_TRACE("title menu render");
}


/*
 * Java: TitleMenu.tick().
 *
 * Moves the selection with up and down; confirming starts the game or opens
 * the instructions and about menus, remembering this one as the parent to
 * return to.
 */
PUBLIC OVERRIDE void titlemenu_tick(Menu* this) {
    TitleMenu* title = (TitleMenu*) this;

    if (input_up.clicked) --title->selected;
    if (input_down.clicked) ++title->selected;

    if (title->selected < 0) title->selected = 0;
    int last = (int) (sizeof(options) / sizeof(options[0])) - 1;
    if (title->selected > last) title->selected = last;

    if (input_attack.clicked || input_menu.clicked) {
        if (title->selected == 0) {
            sound_play(SOUND_TEST);   /* Java: Sound.test.play() */
            game_isInGame = 1;
            world_reset_game();
            game_set_menu(null);
        }

        if (title->selected == 1) {
            menu_parent = &titlemenu.menu;
            game_set_menu(&instructionsmenu);
        }

        if (title->selected == 2) {
            menu_parent = &titlemenu.menu;
            game_set_menu(&aboutmenu);
        }
    }

    LOG_TRACE("title menu tick");
}
