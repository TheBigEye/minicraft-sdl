/*
 * tile.c - The base Tile class and the registry of the 24 tile types
 *          (Java: com.mojang.ld22.level.tile.Tile).
 *
 * `tile_storage` holds the instances, which in Java each came out of a
 * `new`, and the static `tiles` array indexes them by id: the constructor
 * tile_init() registers the object in tile_tiles[id], exactly as `tile_tiles[id] =
 * this` did in Java's Tile.
 *
 * The methods here are the body of the base class: the behaviour any tile
 * that does not override them inherits.
 */
#include "tile.h"

#include <string.h>

#include "cactus_tile.h"
#include "cloud_cactus_tile.h"
#include "cloud_tile.h"
#include "dirt_tile.h"
#include "farmland_tile.h"
#include "flower_tile.h"
#include "grass_tile.h"
#include "hard_rock_tile.h"
#include "hole_tile.h"
#include "infinite_fall_tile.h"
#include "lava_tile.h"
#include "ore_tile.h"
#include "rock_tile.h"
#include "sand_tile.h"
#include "sapling_tile.h"
#include "stairs_tile.h"
#include "tree_tile.h"
#include "tussock_tile.h"
#include "water_tile.h"
#include "wheat_tile.h"

#include "../../entity/entity.h"
#include "../../item/resource/resource.h"
#include "../../debug_handler.h"
#include "../../utils/utils.h"
#include "../level.h"

/* Global counter pacing the occasional ticks. Java: the static Tile.tickCount */
int tile_tickCount = 0;

/*
 * Storage for the Tile instances. There are at most 256 of them, one per
 * id, which is all a level's map byte can hold.
 */
STATIC Tile tile_storage[256];

/* The static registry, indexed by id. Java: public static Tile[] tiles */
Tile* tile_tiles[256];


/* ------------------------------------------------------------------ */
/* Body of the base Tile class                                        */
/* ------------------------------------------------------------------ */

/* Base render(): a bare tile draws nothing. */
PUBLIC void tile_render(Tile* this, Screen* screen, struct Level* level, int x, int y) {
    (void) this;
    (void) screen;
    (void) level;
    (void) x;
    (void) y;
}


/*
 * Base mayPass(): by default you can cross it. A glowworm is the exception: it
 * only gets onto a plain square that has a tree next to it, and then not always.
 * Java (Delux): the Glowworm clause of Tile.mayPass(). Its loops stop one short of
 * y + 1 and x + 1, so the squares counted are the three up and to the left.
 */
PUBLIC boolean tile_may_pass(Tile* this, struct Level* level, int x, int y, struct Entity* e) {
    if (instanceof(e, ENTITY_GLOWWORM)) {
        int treeCount = 0;

        for (int yy = y - 1; yy < y + 1; ++yy) {
            for (int xx = x - 1; xx < x + 1; ++xx) {
                if ((xx != x || yy != y) && level->get_tile(level, xx, yy)->id == TILE_TREE) ++treeCount;
            }
        }

        return treeCount > 0 && this->random.next_int(&this->random, 15 - treeCount) == 0;
    }

    return true;
}


/* Base getLightRadius(): by default it gives off no light. */
PUBLIC int tile_get_light_radius(Tile* this, struct Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 0;
}


/* Base getLightIntensReduce(): a light, if it has one, at full strength. */
PUBLIC int tile_get_light_intens_reduce(Tile* this, struct Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 0;
}


/* Base hurt(): by default damage does not affect it. */
PUBLIC void tile_hurt(Tile* this, struct Level* level, int x, int y, struct Mob* source, int dmg, int attackDir) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;
    (void) source;
    (void) dmg;
    (void) attackDir;
}


/* Base bumpedInto(): by default nothing happens on contact. */
PUBLIC void tile_bumped_into(Tile* this, struct Level* level, int xt, int yt, struct Entity* entity) {
    (void) this;
    (void) level;
    (void) xt;
    (void) yt;
    (void) entity;
}


/* Base tick(): by default there is no occasional update. */
PUBLIC void tile_tick(Tile* this, struct Level* level, int xt, int yt) {
    (void) this;
    (void) level;
    (void) xt;
    (void) yt;
}


/* Base steppedOn(): by default stepping on it does nothing. */
PUBLIC void tile_stepped_on(Tile* this, struct Level* level, int xt, int yt, struct Entity* entity) {
    (void) this;
    (void) level;
    (void) xt;
    (void) yt;
    (void) entity;
}


/* Base interact(): by default no item interacts with the tile. */
PUBLIC boolean tile_interact(Tile* this, struct Level* level, int xt, int yt, struct Player* player, struct Item* item, int attackDir) {
    (void) this;
    (void) level;
    (void) xt;
    (void) yt;
    (void) player;
    (void) item;
    (void) attackDir;

    return false;
}


/* Base use(): by default the use key does nothing. */
PUBLIC boolean tile_use(Tile* this, struct Level* level, int xt, int yt, struct Player* player, int attackDir) {
    (void) this;
    (void) level;
    (void) xt;
    (void) yt;
    (void) player;
    (void) attackDir;

    return false;
}


/* A liquid, as far as edge drawing is concerned? Java: connectsToLiquid() */
PUBLIC boolean tile_connects_to_liquid(Tile* this) {
    return this->connects_to_water || this->connects_to_lava;
}


/* ------------------------------------------------------------------ */
/* Constructor (Java: Tile(int id))                                    */
/* ------------------------------------------------------------------ */

/*
 * Installs the base class methods, registers the tile in tile_tiles[id] and
 * zeroes its data. Subclasses call this first, their `super(id)`, and then
 * override whatever they need.
 */
PUBLIC void tile_init(Tile* this, TileId id) {
    implement_all(this, tile,
        render,
        may_pass,
        get_light_radius,
        get_light_intens_reduce,
        hurt, bumped_into,
        tick,
        stepped_on,
        interact,
        use,
        connects_to_liquid
    );

    random_create(&this->random);
    random_set_seed(&this->random, utils_get_time_ms());

    this->id                 = id;
    this->connects_to_grass  = false;
    this->connects_to_sand   = false;
    this->connects_to_lava   = false;
    this->connects_to_water  = false;

    memset(&this->add, 0, sizeof(this->add));

    if (tile_tiles[id] != null) {
        LOG_WARN("Duplicate tile ids! (%d)", (int) id);
    }

    tile_tiles[id] = this;
}


/*
 * Creates the game's 24 tiles. This is Java's set of static fields on Tile
 * (`public static Tile grass = new GrassTile(0); ...`).
 */
PUBLIC void tile_init_all(void) {
    for (int i = 0; i < 256; ++i) {
        tile_tiles[i] = null;
    }

    memset(tile_storage, 0, sizeof(tile_storage));

    grasstile_init(&tile_storage[TILE_GRASS], TILE_GRASS);
    rocktile_init(&tile_storage[TILE_ROCK], TILE_ROCK);
    watertile_init(&tile_storage[TILE_WATER], TILE_WATER);
    flowertile_init(&tile_storage[TILE_FLOWER], TILE_FLOWER);
    treetile_init(&tile_storage[TILE_TREE], TILE_TREE);
    dirttile_init(&tile_storage[TILE_DIRT], TILE_DIRT);
    sandtile_init(&tile_storage[TILE_SAND], TILE_SAND);
    cactustile_init(&tile_storage[TILE_CACTUS], TILE_CACTUS);
    holetile_init(&tile_storage[TILE_HOLE], TILE_HOLE);
    saplingtile_init(&tile_storage[TILE_TREE_SAPLING], TILE_TREE_SAPLING, TILE_GRASS, TILE_TREE);
    saplingtile_init(&tile_storage[TILE_CACTUS_SAPLING], TILE_CACTUS_SAPLING, TILE_SAND, TILE_CACTUS);
    farmlandtile_init(&tile_storage[TILE_FARMLAND], TILE_FARMLAND);
    wheat_tile_init(&tile_storage[TILE_WHEAT], TILE_WHEAT);
    lavatile_init(&tile_storage[TILE_LAVA], TILE_LAVA);
    stairstile_init(&tile_storage[TILE_STAIRS_DOWN], TILE_STAIRS_DOWN, 0);
    stairstile_init(&tile_storage[TILE_STAIRS_UP], TILE_STAIRS_UP, 1);
    infinitefalltile_init(&tile_storage[TILE_INFINITE_FALL], TILE_INFINITE_FALL);
    cloudtile_init(&tile_storage[TILE_CLOUD], TILE_CLOUD);
    hardrocktile_init(&tile_storage[TILE_HARD_ROCK], TILE_HARD_ROCK);
    oretile_init(&tile_storage[TILE_IRON_ORE], TILE_IRON_ORE, &resource_ironOre);
    oretile_init(&tile_storage[TILE_GOLD_ORE], TILE_GOLD_ORE, &resource_goldOre);
    oretile_init(&tile_storage[TILE_GEM_ORE], TILE_GEM_ORE, &resource_gem);
    cloudcactustile_init(&tile_storage[TILE_CLOUD_CACTUS], TILE_CLOUD_CACTUS);
    tussocktile_init(&tile_storage[TILE_TUSSOCK], TILE_TUSSOCK);
}
