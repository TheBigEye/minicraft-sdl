/*
 * resource.h - The materials of the game
 *              (Java: com.mojang.ld22.item.resource.Resource).
 *
 * Resources are the materials (wood, stone, ores, food, ...), defined as
 * singletons and initialized once at startup. Edible and plantable
 * resources carry extra state in add.*, standing in for the FoodResource
 * and PlantableResource subclasses.
 */
#ifndef ITEM_RESOURCE_RESOURCE_H_
#define ITEM_RESOURCE_RESOURCE_H_ 1

#include "../../gfx/sprite.h"
#include "../../utils/javalang.h"
#include "../../level/tile/tile_id.h"
#include "food_resource.h"
#include "plantable_resource.h"

struct Level;
struct Player;

typedef struct Resource Resource;

struct Resource {
    /*
     * Fixed buffer, not a String: the singletons are static and their
     * names are set once. Java: `public final String name`, whose
     * constructor rejects anything longer than six characters; this port
     * allows 12 (see resource_init()).
     */
    char name[13];
    /* Where the icon is on the sheet. Java: `public final int sprite`, an `x + y * 32` int */
    SpritePx sprite;
    /* Sprite palette. Java: `public final int color` */
    int color;
    union {
        /* Healing and stamina values for edibles. Java: FoodResource */
        FoodResource food;
        /* Planting rules for plantables. Java: PlantableResource */
        PlantableResource plantable;
    } add;
};

/* The singletons, one per material. Java: `public static Resource wood`, ... */
extern Resource resource_wood, resource_stone, resource_flower, resource_acorn, resource_dirt, resource_sand, resource_cactusFlower, resource_seeds, resource_wheat, resource_bread, resource_apple;
extern Resource resource_coal, resource_ironOre, resource_goldOre, resource_ironIngot, resource_goldIngot;
extern Resource resource_slime, resource_glass, resource_cloth, resource_cloud, resource_gem;

/* Constructor: Java: Resource(String name, int sprite, int color) */
PUBLIC void resource_init(Resource* this, const char* name, SpritePx sprite, int color);

/* Initializes every resource singleton; call once at startup. */
PUBLIC void resource_init_all(void);

/*
 * Uses the resource on a tile: planting or eating, depending on the kind.
 * Java: Resource.interactOn(Tile, Level, int, int, Player, int)
 */
PUBLIC boolean resource_interact_on(Resource* this, TileId tile, struct Level* level, int xt, int yt, struct Player* player, int attackDir);

#endif /* ITEM_RESOURCE_RESOURCE_H_ */
