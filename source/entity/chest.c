/*
 * chest.c - The Chest furniture (Java: com.mojang.ld22.entity.Chest).
 *
 * Unlike the crafting stations, a chest stores items: it owns an Inventory
 * that is freed together with the chest, and using it opens the container
 * menu bound to that inventory.
 */
#include "chest.h"

#include <stdlib.h>
#include <string.h>

#include "../game.h"
#include "../gfx/color.h"
#include "../screen/container_menu.h"
#include "inventory.h"
#include "player.h"


/* Constructor: spawns a chest and creates the empty inventory it stores. */
PUBLIC void chest_create(Chest* this) {
    /* The name has to outlive this call: Furniture owns a heap copy of it
     * (Java: `super("Chest")`). */
    furniture_create(&this->furniture, string_new("Chest"));

    /* Java: class Chest extends Furniture, plus its own destructor, which
     * releases the inventory. */
    override_all(this->furniture.entity, chest, use, free);

    this->furniture.entity.type = ENTITY_CHEST;
    this->furniture.col = color_get4(-1, 110, 331, 552);
    this->furniture.sprite = 1;

    inventory_create(&this->inventory);
}


/* Opens the container menu over this chest's own inventory. */
PUBLIC OVERRIDE boolean chest_use(Chest* this, struct Player* player, int attackDir) {
    (void) player;
    (void) attackDir;

    string_copy(containermenu_title, "Chest");
    containermenu_container = &this->inventory;
    game_set_menu(MENU_CONTAINER);

    /* Java: player.game.setMenu(new ContainerMenu(player, "Chest", inventory)); */

    return true;
}


/* Releases the furniture name and the chest inventory. */
PUBLIC OVERRIDE void chest_free(Chest* this) {
    furniture_free(&this->furniture);
    inventory_free(&this->inventory);
}
