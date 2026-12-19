/*
 * stairs_tile.h - The stairs tile (Java: tile.StairsTile).
 *
 * The `leadsUp` flag decides whether it leads up or down a level, and so
 * which set of sprites it uses.
 */
#ifndef LEVEL_TILE_STAIRS_TILE_H_
#define LEVEL_TILE_STAIRS_TILE_H_ 1

#include "tile.h"

#include "../level.h"

/* Constructor. `leadsUp`: true for the way up, false for the way down. */
PUBLIC void stairstile_init(Tile* this, TileId id, boolean leadsUp);

/* Java: StairsTile.render(Screen, Level, int, int) */
PUBLIC OVERRIDE void stairstile_render(Tile* this, Screen* screen, Level* level, int x, int y);

/* Java: StairsTile.getLightRadius(Level, int, int) (Minicraft Delux) */
PUBLIC OVERRIDE int stairstile_get_light_radius(Tile* this, Level* level, int x, int y);

/* Java: StairsTile.getLightIntensReduce(Level, int, int) (Minicraft Delux) */
PUBLIC OVERRIDE int stairstile_get_light_intens_reduce(Tile* this, Level* level, int x, int y);

#endif /* LEVEL_TILE_STAIRS_TILE_H_ */
