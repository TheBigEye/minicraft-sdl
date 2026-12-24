/*
 * won_menu.c - The victory screen
 *              (Java: com.mojang.ld22.screen.WonMenu).
 */
#include "won_menu.h"

#include <stdio.h>
#include <string.h>

#include "../entity/player.h"
#include "../game.h"
#include "../updater.h"
#include "../gfx/color.h"
#include "../gfx/font.h"
#include "../gfx/screen.h"
#include "../input_handler.h"
#include "title_menu.h"
#include "menu.h"


WonMenu wonmenu;


/* Java: new WonMenu(). Installs the methods and arms the input lockout. */
PUBLIC void wonmenu_create(WonMenu* this) {
    this->inputDelay = 60;

    override_all(this->menu, wonmenu, tick, render);
    this->menu.init = wonmenu_init;
}


/* Java: WonMenu.init() */
PUBLIC void wonmenu_init(Menu* this) {
    ((WonMenu*) this)->inputDelay = 60;
}


/* Java: WonMenu.render(Screen). Draws the victory message with the play
 * time and the score. */
PUBLIC OVERRIDE void wonmenu_render(Menu* this, Screen* screen) {
    (void) this;

    char msg[] = "You won! Yay!";
    char timeString[256];

    font_render_frame(screen, "", 0, 1, 3, 18, 9);
    font_draw(msg, strlen(msg), screen, 2 * 8, 4 * 8, color_get4(-1, 555, 555, 555));

    int seconds = updater_gameTime / 60;
    int minutes = seconds / 60;
    int hours = minutes / 60;

    minutes %= 60;
    seconds %= 60;

    if (hours > 0) {
        if (seconds < 10) {
            string_format(timeString, "%dh0%dm", hours, minutes);
        } else {
            string_format(timeString, "%dh%dm", hours, minutes);
        }
    } else {
        if (seconds < 10) {
            string_format(timeString, "%dm 0%ds", minutes, seconds);
        } else {
            string_format(timeString, "%dm %ds", minutes, seconds);
        }
    }

    char time[] = "Time:";
    char scor[] = "Score:";
    char prec[] = "Press C to win";
    char score[32];

    string_format(score, "%d", game_player->score);

    font_draw(time, 5, screen, 2 * 8, 5 * 8, color_get4(-1, 555, 555, 555));
    font_draw(timeString, strlen(timeString), screen, (2 + 5) * 8, 5 * 8, color_get4(-1, 550, 550, 550));
    font_draw(scor, 6, screen, 2 * 8, 6 * 8, color_get4(-1, 555, 555, 555));
    font_draw(score, strlen(score), screen, (2 + 6) * 8, 6 * 8, color_get4(-1, 550, 550, 550));
    font_draw(prec, strlen(prec), screen, 2 * 8, 8 * 8, color_get4(-1, 333, 333, 333));
}


/* Java: WonMenu.tick(). Ignores input for the first 60 ticks, then returns
 * to the title. */
PUBLIC OVERRIDE void wonmenu_tick(Menu* this) {
    WonMenu* won = (WonMenu*) this;

    if (won->inputDelay > 0) {
        --won->inputDelay;
    } else if (input_attack.clicked || input_menu.clicked) {
        game_set_menu(&titlemenu);
    }
}
