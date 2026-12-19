/*
 * level.h - The Level class (Java: com.mojang.ld22.level.Level).
 *
 * A level is the tile grid, the per-tile data and the entities living in
 * it. Five exist at once (sky, surface and three depths), linked by
 * stairs; `depth` decides how the level is generated.
 *
 * The struct stays visible in the header because game.c holds the five
 * levels in a plain array, not through pointers.
 *
 * The methods mirror Level.java, so the code reads the same:
 *
 *     Tile* t = level->get_tile(level, x, y);         // level.getTile(x, y)
 *     level->set_tile(level, x, y, tile_tiles[TILE_DIRT], 0);    // level.setTile(x, y, Tile.dirt, 0)
 *     level->add(level, entity);                       // level.add(entity)
 */
#ifndef LEVEL_LEVEL_H_
#define LEVEL_LEVEL_H_ 1

#include "../entity/entity.h"
#include "../gfx/screen.h"
#include "../utils/array_list.h"
#include "../utils/java_random.h"
#include "tile/tile.h"
#include "../utils/javalang.h"

typedef struct Level Level;

/* The methods of Level, declared once. The slots of the struct below take their
 * types from these prototypes (see method() in javalang.h). */
PUBLIC void          level_render_background(Level* this, Screen* screen, int xScroll, int yScroll);
PUBLIC void          level_render_sprites(Level* this, Screen* screen, int xScroll, int yScroll);
PUBLIC void          level_render_light(Level* this, Screen* screen, int xScroll, int yScroll, int additionalRadius);
PUBLIC void          level_sort_and_render(Level* this, Screen* screen, ArrayList* list);
PUBLIC Tile*         level_get_tile(Level* this, int x, int y);
PUBLIC void          level_set_tile(Level* this, int x, int y, Tile* t, int dataVal);
PUBLIC byte          level_get_data(Level* this, int x, int y);
PUBLIC void          level_set_data(Level* this, int x, int y, int val);
PUBLIC void          level_add(Level* this, Entity* entity);
PUBLIC void          level_remove(Level* this, Entity* e);
PUBLIC void          level_insert_entity(Level* this, int x, int y, Entity* entity);
PUBLIC void          level_remove_entity(Level* this, int x, int y, Entity* entity);
PUBLIC void          level_get_entities(Level* this, ArrayList* list, int x0, int y0, int x1, int y1);
PUBLIC void          level_try_spawn(Level* this, int count);
PUBLIC void          level_tick(Level* this);
PUBLIC void          level_free(Level* this);

struct Level {
    /* --- methods, installed by level_create() --- */

    /* Draws the visible tile layer. Java: renderBackground */
    method(level_render_background) render_background;
    /* Draws the visible entities, sorted by Y. Java: renderSprites */
    method(level_render_sprites) render_sprites;
    /* Builds the light map of what is on screen, every light widened by
     * additionalRadius. Java: renderLight(Screen, int, int, int) */
    method(level_render_light) render_light;
    /* Sorts and draws one row of entities. Java: sortAndRender (private) */
    method(level_sort_and_render) sort_and_render;
    /* The tile at (x, y). Java: getTile */
    #ifdef __INTELLISENSE__
        /* The editor's stand-in for method() cannot say "returns Tile*". */
        Tile* (*get_tile)(Level* this, int x, int y);
    #else
        method(level_get_tile) get_tile;
    #endif
    /* Replaces the tile and resets its data byte. Java: setTile */
    method(level_set_tile) set_tile;
    /* The per-tile data byte. Java: getData */
    method(level_get_data) get_data;
    /* Sets the data byte without touching the tile. Java: setData */
    method(level_set_data) set_data;
    /* Adds an entity; the level owns it from here on. Java: add */
    method(level_add) add;
    /* Removes an entity from the list and its bucket. Java: remove */
    method(level_remove) remove;
    /* Puts an entity in the bucket of the tile it stands on. Java: insertEntity (private) */
    method(level_insert_entity) insert_entity;
    /* Takes an entity out of a tile's bucket. Java: removeEntity (private) */
    method(level_remove_entity) remove_entity;
    /* Entities overlapping the given rectangle. Java: getEntities */
    method(level_get_entities) get_entities;
    /* Attempts `count` spawns, respecting the density. Java: trySpawn */
    method(level_try_spawn) try_spawn;
    /* One simulation tick. Java: tick */
    method(level_tick) tick;
    /* C destructor: frees the grids, the buckets and the entity list. */
    method(level_free) free;

    /* --- data --- */

    /* This level's own generator, seeded by create(). Java: private Random random */
    Random random;
    /* Size in tiles. Java: public int w, h */
    int w, h;
    /* Grid of tile ids, w*h bytes. Java: public byte[] tiles */
    byte* tiles;
    /* Grid of per-tile data. Java: public byte[] data */
    byte* data;
    /* One entity bucket per tile. Java: public List<Entity>[] entitiesInTiles */
    ArrayList** entitiesInTiles;
    /* Palette index of grass here. Java: public int grassColor = 141 */
    int grassColor;
    /* Palette index of dirt here. Java: public int dirtColor = 322 */
    int dirtColor;
    /* Palette index of sand here. Java: public int sandColor = 550 */
    int sandColor;
    /* +1 sky, 0 surface, negative underground. Java: private int depth */
    int depth;
    /* Spacing between spawn attempts. Java: public int monsterDensity = 8 */
    int monsterDensity;
    /* Every entity in the level. Java: public List<Entity> entities */
    ArrayList entities;
};

/*
 * Constructor (Java: Level(int w, int h, int level, Level parentLevel)).
 * Generates the level for its depth and links the stairs to its parent.
 *
 * Java names the third parameter `level` and stores it in the field
 * `depth`; this port calls it `depth` throughout, so that a reader never
 * has to wonder whether `level` means the depth or the object.
 *
 * Java also keeps a `public Player player` reference here. This port uses
 * the game_player global instead, so the field does not exist.
 */
PUBLIC void level_create(Level* this, int w, int h, int depth, Level* parent);


#endif /* LEVEL_LEVEL_H_ */
