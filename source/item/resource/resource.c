/*
 * resource.c - The resource singletons and how they are used
 *              (Java: Resource, FoodResource and PlantableResource).
 */
#include "resource.h"

#include <stdio.h>
#include <string.h>

#include "../../entity/player.h"
#include "../../gfx/color.h"
#include "../../debug_handler.h"
#include "food_resource.h"
#include "plantable_resource.h"


Resource resource_wood;
Resource resource_stone;
Resource resource_flower;
Resource resource_acorn;
Resource resource_dirt;
Resource resource_sand;
Resource resource_cactusFlower;
Resource resource_seeds;
Resource resource_wheat;
Resource resource_bread;
Resource resource_apple;

Resource resource_coal;
Resource resource_ironOre;
Resource resource_goldOre;
Resource resource_ironIngot;
Resource resource_goldIngot;

Resource resource_slime;
Resource resource_glass;
Resource resource_cloth;
Resource resource_cloud;
Resource resource_gem;


/* Tiles each plantable resource may be planted on.
 * Java: the `Tile... sourceTiles` varargs of PlantableResource. */
PRIVATE TileId flower_sources[] = {TILE_GRASS};
PRIVATE TileId acorn_sources[] = {TILE_GRASS, TILE_TUSSOCK};
PRIVATE TileId dirt_sources[] = {TILE_HOLE, TILE_WATER, TILE_LAVA};
PRIVATE TileId sand_sources[] = {TILE_GRASS, TILE_DIRT};
PRIVATE TileId cactus_sources[] = {TILE_SAND};
PRIVATE TileId seeds_sources[] = {TILE_FARMLAND};
PRIVATE TileId cloud_sources[] = {TILE_INFINITE_FALL};


/*
 * Constructor: Java: Resource(String name, int sprite, int color).
 *
 * Java throws a RuntimeException when the name is longer than six
 * characters; the port logs the same condition and truncates instead, so
 * that a bad name cannot take the game down at startup.
 *
 * But here, the limit is 12 characters, because i CAN and because I WANT TO, LOL
 */
PUBLIC void resource_init(Resource* this, const char* name, SpritePx sprite, int color) {
    size_t len = strlen(name);

    if (len > 12) {
        LOG_ERROR("resource name '%s' cannot be longer than 12 characters", name);
        len = 12;
    }

    memset(this->name, 0, sizeof(this->name));
    memcpy(this->name, name, len); /* The NUL padding was zeroed just above. */

    this->sprite = sprite;
    this->color = color;
}


/* Fills every resource singleton with its name, sprite, color and food or
 * plantable extras. Java: the static initializers of class Resource. */
PUBLIC void resource_init_all(void) {
    resource_init(&resource_wood, "Wood", SPRITE(1, 17), color_get4(-1, 200, 531, 430));
    resource_init(&resource_stone, "Stone", SPRITE(2, 17), color_get4(-1, 111, 333, 555));

    plantableresource_init(&resource_flower, "Flower", SPRITE(0, 17), color_get4(-1, 10, 444, 330), TILE_FLOWER, flower_sources, array_length(flower_sources));
    plantableresource_init(&resource_acorn, "Acorn", SPRITE(3, 17), color_get4(-1, 100, 531, 320), TILE_TREE_SAPLING, acorn_sources, array_length(acorn_sources));
    plantableresource_init(&resource_dirt, "Dirt", SPRITE(2, 17), color_get4(-1, 100, 322, 432), TILE_DIRT, dirt_sources, array_length(dirt_sources));
    plantableresource_init(&resource_sand, "Sand", SPRITE(2, 17), color_get4(-1, 110, 440, 550), TILE_SAND, sand_sources, array_length(sand_sources));
    plantableresource_init(&resource_cactusFlower, "Cactus", SPRITE(4, 17), color_get4(-1, 10, 40, 50), TILE_CACTUS_SAPLING, cactus_sources, array_length(cactus_sources));
    plantableresource_init(&resource_seeds, "Seeds", SPRITE(5, 17), color_get4(-1, 10, 40, 50), TILE_WHEAT, seeds_sources, array_length(seeds_sources));

    resource_init(&resource_wheat, "Wheat", SPRITE(6, 17), color_get4(-1, 110, 330, 550));

    foodresource_init(&resource_bread, "Bread", SPRITE(8, 17), color_get4(-1, 110, 330, 550), 2, 5);
    foodresource_init(&resource_apple, "Apple", SPRITE(9, 17), color_get4(-1, 100, 300, 500), 1, 5);

    resource_init(&resource_coal, "COAL", SPRITE(10, 17), color_get4(-1, 000, 111, 111));
    resource_init(&resource_ironOre, "IRON ORE", SPRITE(10, 17), color_get4(-1, 100, 322, 544));
    resource_init(&resource_goldOre, "GOLD ORE", SPRITE(10, 17), color_get4(-1, 110, 440, 553));
    resource_init(&resource_ironIngot, "IRON INGOT", SPRITE(11, 17), color_get4(-1, 100, 322, 544));
    resource_init(&resource_goldIngot, "GOLD INGOT", SPRITE(11, 17), color_get4(-1, 110, 330, 553));

    resource_init(&resource_slime, "SLIME", SPRITE(10, 17), color_get4(-1, 10, 30, 50));
    resource_init(&resource_glass, "glass", SPRITE(12, 17), color_get4(-1, 555, 555, 555));
    resource_init(&resource_cloth, "cloth", SPRITE(1, 17), color_get4(-1, 25, 252, 141));

    plantableresource_init(&resource_cloud, "cloud", SPRITE(2, 17), color_get4(-1, 222, 555, 444), TILE_CLOUD, cloud_sources, array_length(cloud_sources));

    resource_init(&resource_gem, "gem", SPRITE(13, 17), color_get4(-1, 101, 404, 545));
}


/*
 * Using a resource on a tile
 * (Java: Resource.interactOn(Tile, Level, int, int, Player, int), which the
 * FoodResource and PlantableResource subclasses override).
 *
 * Plantables replace one of their source tiles with the target tile;
 * edibles heal the player at a stamina cost. Everything else cannot be used
 * this way.
 */
PUBLIC boolean resource_interact_on(Resource* this, TileId tile, struct Level* level, int xt, int yt, struct Player* player, int attackDir) {
    (void) attackDir;

    LOG_TRACE("resource interactOn: %s on tile %d", this->name, tile);

    if (this == &resource_cloud || this == &resource_flower || this == &resource_acorn || this == &resource_dirt || this == &resource_sand || this == &resource_cactusFlower || this == &resource_seeds) {
        for (int i = 0; i < this->add.plantable.sourceTilesSize; ++i) {
            if (this->add.plantable.sourceTiles[i] == tile) {
                level->set_tile(level, xt, yt, tile_tiles[this->add.plantable.targetTile], 0);

                return true;
            }
        }

        return false;
    } else if (this == &resource_bread || this == &resource_apple) {
        if (player->mob.health < player->mob.maxHealth && player_pay_stamina(player, this->add.food.staminaCost)) {
            mob_heal(&player->mob, this->add.food.heal);

            return true;
        }

        return false;
    }

    return false;
}
