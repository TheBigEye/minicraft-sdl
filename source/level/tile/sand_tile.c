/*
 * sand_tile.c - Behaviour of sand (Java: tile.SandTile).
 *
 * The shovel turns it into dirt and drops a sand resource. When a mob
 * steps on it the data byte is marked and the tile draws footprints, which
 * fade away little by little.
 */
#include "tile.h"
#include "sand_tile.h"

#include <stdlib.h>

#include "../../entity/item_entity.h"
#include "../../gfx/color.h"
#include "../../item/item.h"
#include "../../item/resource_item.h"


/* Constructor: sand blends with its neighbouring sand. */
PUBLIC void sandtile_init(Tile* this, TileId id) {
    tile_init(this, id);

    override_all(this, sandtile, render, tick, stepped_on, interact);

    this->connects_to_sand = true;
}


/* The shovel digs: it becomes dirt and drops sand. */
PUBLIC OVERRIDE boolean sandtile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir) {
    (void) attackDir;

    if (item->id == ITEM_TOOL) {
        if (item->add.tool.type == TOOL_SHOVEL) {
            if (player_pay_stamina(player, 4 - item->add.tool.level)) {
                level->set_tile(level, xt, yt, tile_tiles[TILE_DIRT], 0);

                Random* random = &this->random;

                ItemEntity* entity = new(ItemEntity);
                Item drop;

                resourceitem_create(&drop, &resource_sand);

                itementity_create(entity, drop,
                        xt * 16 + random->next_int(random, 10) + 3,
                        yt * 16 + random->next_int(random, 10) + 3);
                level->add(level, (Entity*) entity);
                return true;
            }
        }
    }

    return false;
}


/* A mob that steps on it leaves a footprint; tick() consumes the data. */
PUBLIC OVERRIDE void sandtile_stepped_on(Tile* this, Level* level, int xt, int yt, Entity* entity) {
    (void) this;

    if (entity_is_mob(entity)) {
        level->set_data(level, xt, yt, 10);
    }
}


/*
 * Footprints fade one step per tick.
 * Java: `if (d > 0)`; testing only for non-zero would keep pushing a
 * negative data byte further down instead of leaving it alone.
 */
PUBLIC OVERRIDE void sandtile_tick(Tile* this, Level* level, int xt, int yt) {
    (void) this;

    int damage = level->get_data(level, xt, yt);

    if (damage > 0) level->set_data(level, xt, yt, damage - 1);
}


/* Draws the four quadrants, with a footprint sprite where it was stepped on. */
PUBLIC OVERRIDE void sandtile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    (void) this;

    int col = color_get4(level->sandColor + 2, level->sandColor, level->sandColor - 110, level->sandColor - 110);
    int transitionColor = color_get4(level->sandColor - 110, level->sandColor, level->sandColor - 110, level->dirtColor);

    boolean u = !level->get_tile(level, x, y - 1)->connects_to_sand;
    boolean d = !level->get_tile(level, x, y + 1)->connects_to_sand;
    boolean l = !level->get_tile(level, x - 1, y)->connects_to_sand;
    boolean r = !level->get_tile(level, x + 1, y)->connects_to_sand;
    boolean steppedOn = level->get_data(level, x, y) > 0;

    if (!u && !l) {
        if (!steppedOn) screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(0, 6), col, 0);
        else screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(3, 7), col, 0);
    } else {
        screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(l ? 19 : 20, u ? 6 : 7), transitionColor, 0);
    }

    if (!u && !r) screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(1, 6), col, 0);
    else screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(r ? 21 : 20, u ? 6 : 7), transitionColor, 0);

    if (!d && !l) screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(2, 6), col, 0);
    else screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(l ? 19 : 20, d ? 8 : 7), transitionColor, 0);

    if (!d && !r) {
        if (!steppedOn) screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(3, 6), col, 0);
        else screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(3, 7), col, 0);
    } else {
        screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(r ? 21 : 20, d ? 8 : 7), transitionColor, 0);
    }
}
