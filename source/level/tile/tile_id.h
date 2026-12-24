/*
 * tile_id.h - The id of every tile type.
 *
 * Java identified each tile by its static field on Tile (`Tile.grass`,
 * `Tile.rock`, ...); here they are the values of this enum, which is also
 * the byte the level's map stores for each square.
 */
#ifndef LEVEL_TILE_TILE_ID_H_
#define LEVEL_TILE_TILE_ID_H_ 1

typedef enum TileId {
    TILE_GRASS,
    TILE_ROCK,
    TILE_WATER,
    TILE_FLOWER,
    TILE_TREE,
    TILE_DIRT,
    TILE_SAND,
    TILE_CACTUS,
    TILE_HOLE,
    TILE_TREE_SAPLING,
    TILE_CACTUS_SAPLING,
    TILE_FARMLAND,
    TILE_WHEAT,
    TILE_LAVA,
    TILE_STAIRS_DOWN,
    TILE_STAIRS_UP,
    TILE_INFINITE_FALL,
    TILE_CLOUD,
    TILE_HARD_ROCK,
    TILE_IRON_ORE,
    TILE_GOLD_ORE,
    TILE_GEM_ORE,
    TILE_CLOUD_CACTUS,
    TILE_TUSSOCK
} TileId;

#endif /* LEVEL_TILE_TILE_ID_H_ */
