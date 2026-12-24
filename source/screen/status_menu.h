/*
 * status_menu.h - The HUD: health, stamina and the item in hand
 *                 (Java: the second half of Game.renderGui()).
 *
 * A Menu that never becomes game_menu: it is game_hud, ticked and drawn under
 * whichever menu is open.
 */
#ifndef SCREEN_STATUS_MENU_H_
#define SCREEN_STATUS_MENU_H_ 1

#include "../gfx/screen.h"
#include "../utils/javalang.h"
#include "menu.h"

typedef struct StatusMenu StatusMenu;

struct StatusMenu {
    /* Java: extends Menu */
    Menu menu;

    /* The held item as the inventory draws it, off screen: copying from here clips the name. */
    Screen strip;
    /* Its name, and where the name starts inside the strip (after the icon and the count). */
    char name[32];
    int nameX;

    /* How far down the box is: 0 when it is in place. */
    int slide;
    /* Ticks the current name has been on show, for its rotation. */
    int scrollTicks;
    /* Whether something was in hand on the last tick. */
    boolean holding;
};

/* The one HUD. */
extern StatusMenu statusmenu;

/* Constructor: installs the StatusMenu methods and reserves the strip. */
PUBLIC void statusmenu_create(StatusMenu* this);

/* Slides the box in or out and times the rotation of a long name. */
PUBLIC OVERRIDE void statusmenu_tick(Menu* this);

/* Puts the box out of sight at once: a new game starts with empty hands. */
PUBLIC void statusmenu_init(Menu* this);

/* Draws the bar, the hearts, the bolts and the box. Java: Game.renderGui() */
PUBLIC OVERRIDE void statusmenu_render(Menu* this, Screen* screen);

/* C destructor: releases the strip. */
PUBLIC void statusmenu_free(StatusMenu* this);

#endif /* SCREEN_STATUS_MENU_H_ */
