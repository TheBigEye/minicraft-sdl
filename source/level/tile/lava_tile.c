/*
 * lava_tile.c - Behaviour of lava (Java: tile.LavaTile).
 *
 * It glows (radius 5), is crossable only by swimming, and is drawn animated
 * with a Random seeded from the position and the tick, just like water.
 */
#include "tile.h"
#include "lava_tile.h"

#include "../../gfx/color.h"
#include "../../utils/java_random.h"

/* The animation generator (Java: the local Random of render()). */
STATIC Random wRandom;


/* Constructor: a liquid that connects to sand and to itself. */
PUBLIC void lavatile_init(Tile* this, TileId id) {
    tile_init(this, id);

    override_all(this, lavatile, render, tick, may_pass, get_light_radius, get_light_intens_reduce);

    this->connects_to_sand = true;
    this->connects_to_lava = true;

    random_create(&wRandom);
}


/* Crossable only by swimming. Java: LavaTile.mayPass() { return e.canSwim(); } */
PUBLIC OVERRIDE boolean lavatile_may_pass(Tile* this, Level* level, int x, int y, Entity* e) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return e->can_swim(e);
}


/* Lava glows. Java: LavaTile.getLightRadius() { return 5; } (Minicraft Delux; the original has 6) */
PUBLIC OVERRIDE int lavatile_get_light_radius(Tile* this, Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 5;
}


/* A little dimmer than a torch. Java: LavaTile.getLightIntensReduce() { return 51; } (Minicraft Delux) */
PUBLIC OVERRIDE int lavatile_get_light_intens_reduce(Tile* this, Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 51;
}


/* Animated surface, with edges against sand or ground. */
PUBLIC OVERRIDE void lavatile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    (void) this;

    /*
     * Java: wRandom.setSeed((tickCount + (x / 2 - y) * 4311) / 10 * 54687121l
     *                       + x * 3271612l + y * 3412987161l);
     *
     * Java does this in 64-bit long and keeps the low 32 bits. The same
     * expression in C int overflows, which is undefined behaviour, so it is done
     * in long long and truncated at the end, exactly as water_tile.c does.
     */
    long long lavaSeed = (long long) (tile_tickCount + (x / 2 - y) * 4311) / 10 * 54687121LL
                       + (long long) x * 3271612LL
                       + (long long) y * 3412987161LL;

    wRandom.set_seed(&wRandom, (int) lavaSeed);

    int col = color_get4(500, 500, 520, 550);
    int transitionColor1 = color_get4(3, 500, level->dirtColor - 111, level->dirtColor);
    int transitionColor2 = color_get4(3, 500, level->sandColor - 110, level->sandColor);

    Tile* up    = level->get_tile(level, x, y - 1);
    Tile* down  = level->get_tile(level, x, y + 1);
    Tile* left  = level->get_tile(level, x - 1, y);
    Tile* right = level->get_tile(level, x + 1, y);

    boolean u = !up->connects_to_lava;
    boolean d = !down->connects_to_lava;
    boolean l = !left->connects_to_lava;
    boolean r = !right->connects_to_lava;

    boolean su = u && up->connects_to_sand;
    boolean sd = d && down->connects_to_sand;
    boolean sl = l && left->connects_to_sand;
    boolean sr = r && right->connects_to_sand;

    if (!u && !l) screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(wRandom.next_int(&wRandom, 4), 6), col, wRandom.next_int(&wRandom, 4));
    else screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(l ? 26 : 27, u ? 6 : 7), (su || sl) ? transitionColor2 : transitionColor1, 0);

    if (!u && !r) screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(wRandom.next_int(&wRandom, 4), 6), col, wRandom.next_int(&wRandom, 4));
    else screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(r ? 28 : 27, u ? 6 : 7), (su || sr) ? transitionColor2 : transitionColor1, 0);

    if (!d && !l) screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(wRandom.next_int(&wRandom, 4), 6), col, wRandom.next_int(&wRandom, 4));
    else screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(l ? 26 : 27, d ? 8 : 7), (sd || sl) ? transitionColor2 : transitionColor1, 0);

    if (!d && !r) screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(wRandom.next_int(&wRandom, 4), 6), col, wRandom.next_int(&wRandom, 4));
    else screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(r ? 28 : 27, d ? 8 : 7), (sd || sr) ? transitionColor2 : transitionColor1, 0);
}


/* Little by little the lava spreads into a neighbouring hole. */
PUBLIC OVERRIDE void lavatile_tick(Tile* this, Level* level, int xt, int yt) {
    Random* random = &this->random;

    int xn = xt;
    int yn = yt;

    if (random->next_boolean(random)) {
        xn += random->next_int(random, 2) * 2 - 1;
    } else {
        yn += random->next_int(random, 2) * 2 - 1;
    }

    if (level->get_tile(level, xn, yn) == tile_tiles[TILE_HOLE]) {
        level->set_tile(level, xn, yn, this, 0);
    }
}
