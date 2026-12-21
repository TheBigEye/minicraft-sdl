/*
 * stairs_tile.c - Behaviour of the stairs (Java: tile.StairsTile).
 *
 * They do nothing on their own: the player triggers the level change by
 * stepping on them. They draw, with the up or down sprite set, and the stairs
 * that lead from the first cave up to the surface let a little daylight in:
 * they glow, and the glow follows the time of day.
 */
#include "tile.h"
#include "stairs_tile.h"

#include "../../game.h"
#include "../../updater.h"
#include "../../gfx/color.h"
#include "../../gfx/daylight.h"


/* Constructor: records whether the stairs lead up or down. */
PUBLIC void stairstile_init(Tile* this, TileId id, boolean leadsUp) {
    tile_init(this, id);

    override_all(this, stairstile, render, get_light_radius, get_light_intens_reduce);

    this->add.stairs.leadsUp = leadsUp;
}


/*
 * Whether these are the stairs that lead up out of the first cave, onto the
 * surface. Java: `leadsUp && level.parentLevel != null && level.parentLevel.depth == 0`,
 * and the level whose parent is the surface is the one at depth -1.
 */
PRIVATE boolean stairstile_is_daylight_exit(Tile* this, Level* level) {
    return this->add.stairs.leadsUp && level->depth == -1;
}


/* The exit to the surface lights its surroundings. Java: StairsTile.getLightRadius() (Minicraft Delux) */
PUBLIC OVERRIDE int stairstile_get_light_radius(Tile* this, Level* level, int x, int y) {
    (void) x;
    (void) y;

    return stairstile_is_daylight_exit(this, level) ? 2 : 0;
}


/* How much of that light there is: by day it is a window, at night it is nearly nothing. */
PUBLIC OVERRIDE int stairstile_get_light_intens_reduce(Tile* this, Level* level, int x, int y) {
    (void) x;
    (void) y;

    return stairstile_is_daylight_exit(this, level) ? daylight_stairs_reduce(updater_dayTime) : 0;
}


/* Draws the four quadrants, according to whether it goes up or down. */
PUBLIC OVERRIDE void stairstile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    int color = color_get4(level->dirtColor, 000, 333, 444);
    int xt    = this->add.stairs.leadsUp ? 2 : 0;

    screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(xt, 8), color, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(xt + 1, 8), color, 0);
    screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(xt, 9), color, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(xt + 1, 9), color, 0);
}
