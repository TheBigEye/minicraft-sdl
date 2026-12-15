/*
 * crafting_menu.h - The crafting menu
 *                   (Java: com.mojang.ld22.screen.CraftingMenu): the
 *                   station recipe browser with its have/cost panels.
 */
#ifndef SCREEN_CRAFTING_MENU_H_
#define SCREEN_CRAFTING_MENU_H_ 1

#include "../utils/javalang.h"
#include "../utils/array_list.h"
#include "menu.h"

typedef struct CraftingMenu CraftingMenu;

struct CraftingMenu {
    /* Java: extends Menu */
    Menu menu;
    /* Java: `private int selected` */
    int selected;
};

/* The one crafting screen; Java builds a new CraftingMenu() per station. */
extern CraftingMenu craftingmenu;

/*
 * Station recipe list to browse.
 *
 * Java: the `List<Recipe> recipes` the constructor receives. The port sets
 * it just before opening the menu, which is the same thing without
 * building a new screen each time.
 */
extern ArrayList* craftingmenu_recipes;

/* Constructor: installs the CraftingMenu methods. Java: new CraftingMenu() */
PUBLIC void craftingmenu_create(CraftingMenu* this);

/* Java: CraftingMenu.tick() */
PUBLIC OVERRIDE void craftingmenu_tick(Menu* this);

/* Java: CraftingMenu.init() */
PUBLIC void craftingmenu_init(Menu* this);

/* Java: CraftingMenu.render(Screen) */
PUBLIC OVERRIDE void craftingmenu_render(Menu* this, Screen* screen);

#endif /* SCREEN_CRAFTING_MENU_H_ */
