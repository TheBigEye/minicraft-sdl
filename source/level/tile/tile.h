/*
 * tile.h - The Tile class (Java: com.mojang.ld22.level.tile.Tile).
 *
 * Every tile type is a Tile instance carrying its own methods, just as in
 * the original, where each one was a subclass (`class RockTile extends
 * Tile`). The base constructor, tile_init(), installs the default
 * implementations and registers the tile in the static `tiles` array, the
 * way Tile(int id) does in Java; each subclass calls tile_init() and then
 * overrides the methods it needs.
 *
 * The level stores ids (one byte per square) and Level.get_tile() hands
 * back the object, exactly as Level.getTile() does in Java:
 *
 *     Tile* t = level->get_tile(level, x, y);
 *     t->stepped_on(t, level, x, y, entity);
 */
#ifndef LEVEL_TILE_TILE_H_
#define LEVEL_TILE_TILE_H_ 1

#include "tile_id.h"

#include "../../gfx/screen.h"
#include "../../utils/java_random.h"
#include "../../utils/javalang.h"

/* Forward declarations: Tile is referenced from all over the tree. */
struct Level;
struct Entity;
struct Mob;
struct Player;
struct Item;

typedef struct Tile Tile;

/* The methods of Tile, declared once: the slots of the struct below take their
 * types from these prototypes (see method() in javalang.h). */
PUBLIC void    tile_render(Tile* this, Screen* screen, struct Level* level, int x, int y);
PUBLIC boolean tile_may_pass(Tile* this, struct Level* level, int x, int y, struct Entity* e);
PUBLIC int     tile_get_light_radius(Tile* this, struct Level* level, int x, int y);
PUBLIC int     tile_get_light_intens_reduce(Tile* this, struct Level* level, int x, int y);
PUBLIC void    tile_hurt(Tile* this, struct Level* level, int x, int y, struct Mob* source, int dmg, int attackDir);
PUBLIC void    tile_bumped_into(Tile* this, struct Level* level, int xt, int yt, struct Entity* entity);
PUBLIC void    tile_tick(Tile* this, struct Level* level, int xt, int yt);
PUBLIC void    tile_stepped_on(Tile* this, struct Level* level, int xt, int yt, struct Entity* entity);
PUBLIC boolean tile_interact(Tile* this, struct Level* level, int xt, int yt, struct Player* player, struct Item* item, int attackDir);
PUBLIC boolean tile_use(Tile* this, struct Level* level, int xt, int yt, struct Player* player, int attackDir);
PUBLIC boolean tile_connects_to_liquid(Tile* this);

struct Tile {
    /* --- methods: installed by tile_init(), overridden by the subclasses --- */

    /* Draws the square. Java: render(Screen, Level, int, int) */
    method(tile_render) render;
    /* Can it be walked or swum onto? Java: mayPass(Level, int, int, Entity) */
    method(tile_may_pass) may_pass;
    /* Light it gives off; lava, ore and the stairs to the surface glow.
     * Java: getLightRadius(Level, int, int) */
    method(tile_get_light_radius) get_light_radius;
    /* How much weaker than full that light is, 0..255.
     * Java: getLightIntensReduce(Level, int, int) (Minicraft Delux) */
    method(tile_get_light_intens_reduce) get_light_intens_reduce;
    /* Mining or hitting damage. Java: hurt(Level, int, int, Mob, int, int) */
    method(tile_hurt) hurt;
    /* Something walked into the square. Java: bumpedInto(Level, int, int, Entity) */
    method(tile_bumped_into) bumped_into;
    /* Occasional update: growth, spreading. Java: tick(Level, int, int) */
    method(tile_tick) tick;
    /* Something stepped onto the square. Java: steppedOn(Level, int, int, Entity) */
    method(tile_stepped_on) stepped_on;
    /* Using an item on the square: a shovel, a hoe... Java: interact(...) */
    method(tile_interact) interact;
    /* The use key on the square. Java: use(Level, int, int, Player, int) */
    method(tile_use) use;
    /* Liquid, for edge drawing? Java: connectsToLiquid() */
    method(tile_connects_to_liquid) connects_to_liquid;

    /* --- data --- */

    /*
     * This tile's own generator, for the randomness inside tick(), just
     * like Java's `protected Random random` in Tile.
     */
    Random random;

    /* Its own id, for the hooks that only receive the Tile. */
    TileId id;

    /* Configuration each subclass fixes in its init. */
    union {
        struct { boolean leadsUp; } stairs;
        struct { TileId onType; TileId growsTo; } sapling;
        struct { struct Resource* toDrop; int color; } ore;
    } add;

    /* Edge-blending flags, one bit each. Declared unsigned (not boolean)
     * on purpose: a signed 1-bit field only holds -1/0, so storing `true`
     * (1) in it truncates, which clang rejects under -Werror. */
    unsigned int connects_to_grass : 1;
    unsigned int connects_to_sand  : 1;
    unsigned int connects_to_lava  : 1;
    unsigned int connects_to_water : 1;
};

/*
 * The static tile registry, indexed by id. Java: `public static Tile[] tiles`.
 * tile_init() fills it in, the way `tile_tiles[id] = this` does in Java.
 */
extern Tile* tile_tiles[256];

/* Creates and installs the 24 tile types. Called once at startup. */
PUBLIC void tile_init_all(void);

/* --- Implementations of the base Tile class (Java: the body of Tile) --- */
PUBLIC void    tile_init(Tile* this, TileId id);

/* Global counter pacing the occasional ticks. Java: the static Tile.tickCount */
extern int tile_tickCount;

#endif /* LEVEL_TILE_TILE_H_ */
