/*
 * plantable_resource.h - The extra data of a plantable resource
 *                        (Java: com.mojang.ld22.item.resource.PlantableResource).
 */
#ifndef ITEM_RESOURCE_PLANTABLE_RESOURCE_H_
#define ITEM_RESOURCE_PLANTABLE_RESOURCE_H_ 1

#include "../../utils/javalang.h"
#include "../../level/tile/tile.h"

struct Resource;

/*
 * Extra per-resource state for plantables.
 *
 * Java keeps `private List<Tile> sourceTiles`; the port keeps a borrowed
 * array plus its length, because the tables are static and never freed.
 */
typedef struct PlantableResource PlantableResource;

struct PlantableResource {
    /* Number of tiles this may be planted on. */
    int sourceTilesSize;
    /* Tile the source becomes when planted. Java: `private Tile targetTile` */
    TileId targetTile;
    /* Tiles this may be planted on. Java: `private List<Tile> sourceTiles` */
    TileId* sourceTiles;
};

/*
 * Constructor: fills the Resource fields, then the planting rules.
 * Java: PlantableResource(String, int, int, Tile targetTile, Tile... sourceTiles)
 */
PUBLIC void plantableresource_init(struct Resource* this, const char* name, SpritePx sprite, int color, TileId target, TileId* sources, int size);

#endif /* ITEM_RESOURCE_PLANTABLE_RESOURCE_H_ */
