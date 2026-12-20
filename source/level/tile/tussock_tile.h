/*
 * tussock_tile.h - The tussock, a tuft of wild grass
 *                  (Java: tile.TussockTile of Minicraft Delux).
 *
 * Drawn on top of grass. A shovel, a hoe or a plain hit pulls it up, leaving
 * grass behind and dropping seeds. The data byte decides how many tufts there
 * are and where they sit.
 */
#ifndef LEVEL_TILE_TUSSOCK_TILE_H_
#define LEVEL_TILE_TUSSOCK_TILE_H_ 1

#include "tile.h"

#include "../level.h"
#include "../../entity/mob.h"
#include "../../entity/player.h"
#include "../../item/item.h"

/* Constructor */
PUBLIC void tussocktile_init(Tile* this, TileId id);

/* Java: TussockTile.render(Screen, Level, int, int) */
PUBLIC OVERRIDE void tussocktile_render(Tile* this, Screen* screen, Level* level, int x, int y);

/* Java: TussockTile.hurt(Level, int, int, Mob, int, int) */
PUBLIC OVERRIDE void tussocktile_hurt(Tile* this, Level* level, int x, int y, Mob* source, int dmg, int attackDir);

/* Java: TussockTile.interact(Level, int, int, Player, Item, int) */
PUBLIC OVERRIDE boolean tussocktile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir);

#endif /* LEVEL_TILE_TUSSOCK_TILE_H_ */
