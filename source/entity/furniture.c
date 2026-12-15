/*
 * furniture.c - The Furniture base class
 *               (Java: com.mojang.ld22.entity.Furniture).
 *
 * Placeable stationary entities: crafting stations, chests and lanterns.
 * They block movement, render a single sprite and can be picked back up
 * with the power glove into a furniture item.
 */
#include "furniture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../item/furniture_item.h"
#include "../item/item.h"
#include "anvil.h"
#include "chest.h"
#include "entity.h"
#include "furnace.h"
#include "inventory.h"
#include "lantern.h"
#include "oven.h"
#include "player.h"
#include "workbench.h"


/* Furniture always blocks other entities, as in Java. */
PUBLIC OVERRIDE boolean furniture_blocks(Furniture* this, Entity* other) {
    /* Java: Furniture.blocks(Entity e) { return true; } */
    (void) this;
    (void) other;

    return true;
}


/* Class-tag test for the six furniture subclasses. */
PUBLIC boolean entity_is_furniture(Entity* entity) {
    switch (entity->type) {
        case ENTITY_ANVIL:
        case ENTITY_CHEST:
        case ENTITY_FURNACE:
        case ENTITY_LANTERN:
        case ENTITY_OVEN:
        case ENTITY_WORKBENCH:
            return true;
        default:
            return false;
    }
}


/* Factory: the C counterpart of Java's new Anvil(), new Chest() and so on. */
PUBLIC Furniture* entity_create_furniture(EntityId id) {
    Furniture* furn = null;

    switch (id) {
        case ENTITY_ANVIL:
            furn = (Furniture*) new(Anvil);
            if (furn) anvil_create((Anvil*) furn);
            break;
        case ENTITY_CHEST:
            furn = (Furniture*) new(Chest);
            if (furn) chest_create((Chest*) furn);
            break;
        case ENTITY_FURNACE:
            furn = (Furniture*) new(Furnace);
            if (furn) furnace_create((Furnace*) furn);
            break;
        case ENTITY_LANTERN:
            furn = (Furniture*) new(Lantern);
            if (furn) lantern_create((Lantern*) furn);
            break;
        case ENTITY_OVEN:
            furn = (Furniture*) new(Oven);
            if (furn) oven_create((Oven*) furn);
            break;
        case ENTITY_WORKBENCH:
            furn = (Furniture*) new(Workbench);
            if (furn) workbench_create((Workbench*) furn);
            break;
        default:
            break;
    }

    return furn;
}


/*
 * Copies an instance so it can leave the level: the power glove picks a
 * piece of furniture up, and what goes into the item has to be a copy,
 * because the original is about to be removed and freed by the level.
 *
 * The copy is built by hand, not with memcpy(). A flat copy would carry two
 * things it must not:
 *
 *   - the owned `name`, which furniture_free() deletes and which the
 *     original's destructor is about to delete as well (so the copy would
 *     have to steal it, leaving the original in a state its own destructor
 *     does not expect); and
 *   - the embedded Inventory of a Chest, whose growing array would then be
 *     shared by two destructors.
 *
 * Everything else is plain data. The defaults come from furniture_create(),
 * then each subclass's constructor, and the per-instance fields are copied
 * one by one, so a field added to Furniture later cannot be silently
 * dropped the way memcpy() would silently carry it.
 */
PUBLIC Furniture* furniture_create_copy(Furniture* old) {
    Furniture* copy;

    /*
     * One constructor per subclass, because each one installs its own method
     * table and its own destructor; only Chest also carries extra state.
     * Every other subclass is a typedef of Furniture, so the pointer comes
     * straight back.
     */
    switch (old->entity.type) {
        case ENTITY_WORKBENCH:
            copy = new(Furniture);
            workbench_create(copy);
            break;

        case ENTITY_LANTERN:
            copy = new(Furniture);
            lantern_create(copy);
            break;

        case ENTITY_OVEN:
            copy = new(Furniture);
            oven_create(copy);
            break;

        case ENTITY_FURNACE:
            copy = new(Furniture);
            furnace_create(copy);
            break;

        case ENTITY_ANVIL:
            copy = new(Furniture);
            anvil_create(copy);
            break;

        case ENTITY_CHEST: {
            Chest* c = new(Chest);
            chest_create(c);
            copy = &c->furniture;
            break;
        }

        default:
            return null;
    }

    if (!copy) return null;

    /* Plain data first. */
    copy->entity.x          = old->entity.x;
    copy->entity.y          = old->entity.y;
    copy->entity.xr         = old->entity.xr;
    copy->entity.yr         = old->entity.yr;
    copy->entity.removed    = old->entity.removed;
    copy->entity.level      = old->entity.level;
    copy->pushTime          = old->pushTime;
    copy->pushDir           = old->pushDir;
    copy->col               = old->col;
    copy->sprite            = old->sprite;

    /* The name is owned, so the copy takes a copy of it. */
    if (old->name) {
        delete(copy->name);

        copy->name = new_array(char, strlen(old->name) + 1);
        strcpy(copy->name, old->name);
    }

    /*
     * A picked-up chest is empty: what it held stays with the original, and
     * its items were already detached from it when it was placed.
     */
    return copy;
}


/* Constructor: copies the display name and sets the small bounding box. */
PUBLIC void furniture_create(Furniture* this, String name) {
    entity_create(&this->entity);   /* super() */

    /* What Furniture overrides from Entity.
     * Java: class Furniture extends Entity */
    this->entity.tick       = (entity_tick_fn) furniture_tick;
    this->entity.render     = (entity_render_fn) furniture_render;
    this->entity.blocks     = (entity_blocks_fn) furniture_blocks;
    this->entity.touched_by = (entity_touched_by_fn) furniture_touched_by;
    this->entity.free       = (entity_free_fn) furniture_free;

    this->pushTime = 0;
    this->pushDir = -1;
    this->col = 0;
    this->sprite = 0;
    this->shouldTake = null;

    this->name = name;
    this->entity.xr = 3;
    this->entity.yr = 3;
}


/* Base furniture has no per-tick behaviour of its own. */
PUBLIC OVERRIDE void furniture_tick(Furniture* this) {
    if (this->shouldTake) {
        Item* item = this->shouldTake->activeItem;

        if (item && item->id == ITEM_POWERGLOVE) {
            Furniture* cp = furniture_create_copy(this);

            /*
             * If the copy could not be made, the furniture stays in the
             * world: removing it here would destroy a chest and its contents
             * for a failed allocation.
             */
            if (cp) {
                entity_remove(&this->entity);
                inventory_add_no_copy(&this->shouldTake->inventory, 0, item);

                item = new(Item);
                furnitureitem_create(item, cp);
                this->shouldTake->activeItem = item;
            }
        }

        this->shouldTake = null;
    }

    if (this->pushDir == 0) entity_move(&this->entity, 0, 1);
    if (this->pushDir == 1) entity_move(&this->entity, 0, -1);
    if (this->pushDir == 2) entity_move(&this->entity, -1, 0);
    if (this->pushDir == 3) entity_move(&this->entity, 1, 0);

    this->pushDir = -1;

    if (this->pushTime > 0) --this->pushTime;
}


/* Draws the furniture's single sprite at its position. */
PUBLIC OVERRIDE void furniture_render(Furniture* this, Screen* screen) {
    int x = this->entity.x;
    int y = this->entity.y;
    int sprite = this->sprite;
    int col = this->col;

    screen->render(screen, x - 8, y - 8 - 4, sprite * 2 + 8 * 32, col, 0);
    screen->render(screen, x - 0, y - 8 - 4, sprite * 2 + 8 * 32 + 1, col, 0);
    screen->render(screen, x - 8, y - 0 - 4, sprite * 2 + 8 * 32 + 32, col, 0);
    screen->render(screen, x - 0, y - 0 - 4, sprite * 2 + 8 * 32 + 33, col, 0);
}


/* A player walking into it pushes it, in the direction it is facing. */
PUBLIC OVERRIDE void furniture_touched_by(Furniture* this, Entity* entity) {
    if (instanceof(entity, ENTITY_PLAYER) && this->pushTime == 0) {
        this->pushDir = ((Mob*) entity)->dir;
        this->pushTime = 10;
    }
}


/* Pickup handling when the power glove grabs the furniture. */
PUBLIC void furniture_take(Furniture* this, Player* player) {
    this->shouldTake = player;
}


/* Releases the heap-allocated display name. */
PUBLIC OVERRIDE void furniture_free(Furniture* this) {
    delete(this->name);
}
