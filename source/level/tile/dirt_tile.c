/*
 * dirt_tile.c - Behaviour of dirt (Java: tile.DirtTile).
 *
 * The shovel digs a hole and drops dirt, the hoe turns the square into
 * farmland. Both actions cost stamina.
 */
#include "tile.h"
#include "dirt_tile.h"

#include <stdlib.h>

#include "../../entity/item_entity.h"
#include "../../gfx/color.h"
#include "../../item/resource_item.h"
#include "../../sound/sound.h"


/* Constructor: dirt is walkable and worked with a shovel or a hoe. */
PUBLIC void dirttile_init(Tile* this, TileId id) {
    tile_init(this, id);

    override_all(this, dirttile, render, interact);
}


/* Shovel -> hole + loose dirt; hoe -> farmland. */
PUBLIC OVERRIDE boolean dirttile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir) {
    (void) attackDir;

    if (item->id == ITEM_TOOL) {
        if (item->add.tool.type == TOOL_SHOVEL) {
            if (player_pay_stamina(player, 4 - item->add.tool.level)) {
                level->set_tile(level, xt, yt, tile_tiles[TILE_HOLE], 0);

                Random* random = &this->random;
                ItemEntity* entity = new(ItemEntity);
                Item drop;

                resourceitem_create(&drop, &resource_dirt);

                itementity_create(entity, drop,
                        xt * 16 + random->next_int(random, 10) + 3,
                        yt * 16 + random->next_int(random, 10) + 3);
                level->add(level, (Entity*) entity);

                sound_play(SOUND_MONSTERHURT);
                return true;
            }
        }

        if (item->add.tool.type == TOOL_HOE) {
            if (player_pay_stamina(player, 4 - item->add.tool.level)) {
                level->set_tile(level, xt, yt, tile_tiles[TILE_FARMLAND], 0);
                sound_play(SOUND_MONSTERHURT);
                return true;
            }
        }
    }

    return false;
}


/* Draws the four quadrants of dirt with the level's palette. */
PUBLIC OVERRIDE void dirttile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    (void) this;

    int col = color_get4(level->dirtColor, level->dirtColor, level->dirtColor - 111, level->dirtColor - 111);

    screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(0, 6), col, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(1, 6), col, 0);
    screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(2, 6), col, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(3, 6), col, 0);
}
