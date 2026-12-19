/*
 * stairs_tile.c - Behaviour of the stairs (Java: tile.StairsTile).
 *
 * They do nothing on their own: the player triggers the level change by
 * stepping on them. They only draw, with the up or down sprite set.
 */
#include "tile.h"
#include "stairs_tile.h"

#include "../../gfx/color.h"


/* Constructor: records whether the stairs lead up or down. */
PUBLIC void stairstile_init(Tile* this, TileId id, boolean leadsUp) {
    tile_init(this, id);

    override_all(this, stairstile, render);

    this->add.stairs.leadsUp = leadsUp;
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
