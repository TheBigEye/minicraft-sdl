/*
 * tussock_tile.c - Behaviour of the tussock (Java: tile.TussockTile of Minicraft
 * Delux).
 *
 * Wild grass on top of a grass square. Its data byte, 0 to 127, says what it looks
 * like: bit 0 is the amount (one tuft or two), bit 1 mirrors the first tuft, and
 * the other bits move the tufts around inside the square. The shovel, the hoe or
 * a hit pull it up: the square is plain grass again and seeds are left behind.
 */
#include "tile.h"
#include "tussock_tile.h"

#include <stdlib.h>

#include "../../entity/item_entity.h"
#include "../../gfx/color.h"
#include "../../item/item.h"
#include "../../item/resource_item.h"


/* Constructor: tufts draw on grass, so they share its edges. */
PUBLIC void tussocktile_init(Tile* this, TileId id) {
    tile_init(this, id);

    override_all(this, tussocktile, render, hurt, interact);

    this->connects_to_grass = true;
}


/* Grass underneath, plus one or two tufts placed by the data byte. */
PUBLIC OVERRIDE void tussocktile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    (void) this;

    Tile* grass = tile_tiles[TILE_GRASS];

    grass->render(grass, screen, level, x, y);

    int data = level->get_data(level, x, y);
    int amount = data % 2;
    int col = color_get4(-1, level->grassColor - 101, level->grassColor + 10, -1);
    int rotate1 = (data >> 1) % 2;

    if (amount == 0) {
        screen->render(screen, x * 16 + (data >> 2) % 5 * 2, y * 16, SPRITE(22, 8), col, rotate1);
    } else {
        int rotate2 = (data >> 2) % 2;
        int shape1 = (data >> 3) % 4;
        int shape2 = (data >> 5) % 4;

        screen->render(screen, x * 16 + shape1, y * 16 + shape2 - 1, SPRITE(22, 8), col, rotate1);
        screen->render(screen, x * 16 + 8 - shape2, y * 16 + 8 - shape2 + 1, SPRITE(22, 8), col, rotate2);
    }
}


/* Drops `count` seeds on the square, as Java's Level.addResource(seeds, x, y, count). */
PRIVATE void tussocktile_drop_seeds(Tile* this, Level* level, int x, int y, int count) {
    Random* random = &this->random;

    for (int i = 0; i < count; ++i) {
        ItemEntity* ent = new(ItemEntity);
        Item res;

        resourceitem_create(&res, &resource_seeds);

        itementity_create(ent, res,
                x * 16 + random->next_int(random, 10) + 3,
                y * 16 + random->next_int(random, 10) + 3);
        level->add(level, (Entity*) ent);
    }
}


/* The shovel or the hoe pull it up: one seed, or two for a double tuft. */
PUBLIC OVERRIDE boolean tussocktile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir) {
    (void) attackDir;

    if (item->id == ITEM_TOOL) {
        if (item->add.tool.type == TOOL_SHOVEL || item->add.tool.type == TOOL_HOE) {
            if (player_pay_stamina(player, 4 - item->add.tool.level)) {
                int count = level->get_data(level, xt, yt) % 2 + 1;

                level->set_tile(level, xt, yt, tile_tiles[TILE_GRASS], 0);
                tussocktile_drop_seeds(this, level, xt, yt, count);
                return true;
            }
        }
    }

    return false;
}


/* A hit pulls it up too, with a chance of one more seed. */
PUBLIC OVERRIDE void tussocktile_hurt(Tile* this, Level* level, int x, int y, Mob* source, int dmg, int attackDir) {
    (void) source;
    (void) dmg;
    (void) attackDir;

    Random* random = &this->random;

    int count = level->get_data(level, x, y) % 2;
    int extra = random->next_int(random, count * 3 + 4) > 2 ? 1 : 0;

    level->set_tile(level, x, y, tile_tiles[TILE_GRASS], 0);
    tussocktile_drop_seeds(this, level, x, y, count + extra);
}
