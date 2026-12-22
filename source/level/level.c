/*
 * level.c - Implementation of the Level class.
 *
 * Generation by depth, tile and data access, entity bookkeeping (a list
 * plus one bucket per tile), tile and sprite rendering, the light map and
 * the simulation tick with its spawn attempt.
 */
#include "level.h"

#include <stdlib.h>
#include <string.h>

#include "levelgen/level_gen.h"
#include "tile/tile.h"

#include "../entity/air_wizard.h"
#include "../entity/slime.h"
#include "../entity/zombie.h"
#include "../gfx/screen.h"
#include "../debug_handler.h"
#include "../utils/array_list.h"
#include "../utils/java_random.h"
#include "../utils/utils.h"


/*
 * Painter's order for qsort: lower entities are drawn last, so they cover
 * the ones behind them. Java: the private Comparator field spriteSorter.
 */
PRIVATE int level_sprite_sorter(const void* a, const void* b) {
    Entity* e0 = *(Entity**) a;
    Entity* e1 = *(Entity**) b;

    return e0->y - e1->y;
}


/*
 * Generates the level for its depth and, when there is a parent, turns the
 * parent's down-stairs into up-stairs here, ringed with hard rock on the
 * surface or dirt underground so that they stay reachable.
 */
PUBLIC void level_create(Level* this, int w, int h, int depth, Level* parent) {
    /*
     * Both grids are w * h elements, so the dimensions are checked before
     * anything is allocated. `int * int` is not provably positive, and casting a
     * negative product to size_t gives an astronomical allocation size, which
     * trips -Walloc-size-larger-than= (on by default in GCC; it started firing on
     * this line with the sharper value-range analysis of GCC 15). Every caller
     * passes 128; the two checks make that provable instead of merely true, and
     * the second also catches an overflowing product.
     */
    if (w <= 0 || h <= 0) {
        LOG_ERROR("level_create: invalid dimensions %dx%d", w, h);
        return;
    }

    int tiles_count = w * h;

    if (tiles_count <= 0) {
        LOG_ERROR("level_create: %dx%d overflows the tile count", w, h);
        return;
    }

    implement_all(
        this,
        level,
        render_background,
        render_sprites,
        render_light,
        sort_and_render,
        get_tile, set_tile,
        get_data,
        set_data,
        add,
        remove,
        insert_entity,
        remove_entity,
        get_entities,
        try_spawn,
        tick,
        free
    );

    random_create(&this->random);
    random_set_seed(&this->random, utils_get_time_ms());

    arraylist_create(&this->entities);

    this->dirtColor      = depth < 0 ? 222 : 322;
    this->grassColor     = 141;
    this->sandColor      = 550;
    this->monsterDensity = 8;

    this->depth = depth;
    this->w     = w;
    this->h     = h;

    if (depth == 0) {
        levelgen_create_and_validate_top_map(&this->tiles, &this->data, w, h);

    } else if (depth < 0) {
        levelgen_create_and_validate_underground_map(&this->tiles, &this->data, w, h, -depth);
        this->monsterDensity = 4;

    } else {
        levelgen_create_and_validate_sky_map(&this->tiles, &this->data, w, h);
        this->monsterDensity = 4;
    }

    if (parent) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                if (parent->get_tile(parent, x, y) != tile_tiles[TILE_STAIRS_DOWN]) continue;

                this->set_tile(this, x, y, tile_tiles[TILE_STAIRS_UP], 0);

                /* Safety ring around the stairs. */
                Tile* ring = depth == 0 ? tile_tiles[TILE_HARD_ROCK] : tile_tiles[TILE_DIRT];

                this->set_tile(this, x - 1, y - 1, ring, 0);
                this->set_tile(this, x + 1, y - 1, ring, 0);
                this->set_tile(this, x - 1, y + 1, ring, 0);
                this->set_tile(this, x + 1, y + 1, ring, 0);
                this->set_tile(this, x - 1, y,     ring, 0);
                this->set_tile(this, x + 1, y,     ring, 0);
                this->set_tile(this, x,     y - 1, ring, 0);
                this->set_tile(this, x,     y + 1, ring, 0);
            }
        }
    }

    /* Buckets are created the first time an entity stands on a tile. */
    this->entitiesInTiles = new_array(ArrayList*, tiles_count);

    /* The Air Wizard lives in the sky. Java: if (level == 1) add(new AirWizard()) */
    if (depth == 1) {
        AirWizard* wizard = new(AirWizard);
        airwizard_create(wizard);

        wizard->mob.entity.x = w * 8;
        wizard->mob.entity.y = h * 8;

        this->add(this, &wizard->mob.entity);
    }
}


/* Draws every visible tile; each tile draws itself. */
PUBLIC void level_render_background(Level* this, Screen* screen, int xScroll, int yScroll) {
    int xo = xScroll >> 4;
    int yo = yScroll >> 4;

    int w = (screen->w + 15) >> 4;
    int h = (screen->h + 15) >> 4;

    screen->set_offset(screen, xScroll, yScroll);

    for (int y = yo; y <= h + yo; ++y) {
        for (int x = xo; x <= w + xo; ++x) {
            Tile* tile = this->get_tile(this, x, y);
            tile->render(tile, screen, this, x, y);
        }
    }

    screen->set_offset(screen, 0, 0);
}


/* Sorts the row by Y (painter's order) and draws it. Java: sortAndRender */
PUBLIC void level_sort_and_render(Level* this, Screen* screen, ArrayList* list) {
    (void) this;

    if (list->size <= 0) return;

    qsort(list->elements, (size_t) list->size, sizeof(void*), level_sprite_sorter);

    for_each(Entity*, e, list) {
        e->render(e, screen);
    }
}


/* Collects the entities that touch the viewport and draws them in order. */
PUBLIC void level_render_sprites(Level* this, Screen* screen, int xScroll, int yScroll) {
    ArrayList rowSprites;
    arraylist_create(&rowSprites);

    int xo = xScroll >> 4;
    int yo = yScroll >> 4;

    int w = (screen->w + 15) >> 4;
    int h = (screen->h + 15) >> 4;

    screen->set_offset(screen, xScroll, yScroll);

    for (int y = yo; y < h + yo; ++y) {
        for (int x = xo; x <= w + xo; ++x) {
            if (x < 0 || y < 0 || x >= this->w || y >= this->h) continue;

            ArrayList* ents = this->entitiesInTiles[x + y * this->w];

            if (!ents) continue;

            for (int i = 0; i < ents->size; ++i) {
                rowSprites.add(&rowSprites, ents->elements[i]);
            }
        }

        if (rowSprites.size > 0) {
            this->sort_and_render(this, screen, &rowSprites);
        }

        rowSprites.clear(&rowSprites);
    }

    rowSprites.free(&rowSprites);
    screen->set_offset(screen, 0, 0);
}


/*
 * The light pass: start from a dark map and add the light of every entity and
 * of every tile that shines. The caller darkens the finished screen with it
 * (screen_overlay()): in the caves always, on the surface and in the sky at
 * night.
 *
 * Each light has a radius, a strength that its source may hold back
 * (get_light_intens_reduce) and a centre that sits a few pixels off the
 * source's position (get_light_y_shift). `additionalRadius` widens all of them:
 * the dusk and the dawn make the lights bigger, so the world does not go dark in
 * one step.
 *
 * Above ground the player does not light up the world by themselves: only when
 * they carry something that shines, which is a radius above their own 2.
 * Java: Level.renderLight(Screen, int, int, int) of Minicraft Delux.
 */
PUBLIC void level_render_light(Level* this, Screen* screen, int xScroll, int yScroll, int additionalRadius) {
    int xo = xScroll >> 4;
    int yo = yScroll >> 4;

    int w = (screen->w + 15) >> 4;
    int h = (screen->h + 15) >> 4;
    int r = 4;

    screen->set_offset(screen, xScroll, yScroll);

    for (int y = yo - r; y <= h + yo + r; ++y) {
        for (int x = xo - r; x <= w + xo + r; ++x) {
            if (x < 0 || y < 0 || x >= this->w || y >= this->h) continue;

            ArrayList* entities = this->entitiesInTiles[x + y * this->w];

            if (entities) {
                for_each(Entity*, e, entities) {
                    int lr = e->get_light_radius(e);

                    if (lr <= 0) continue;
                    if (this->depth >= 0 && instanceof(e, ENTITY_PLAYER) && lr <= 2) continue;

                    screen->render_light(screen, e->x, e->y + e->get_light_y_shift(e), (lr + additionalRadius) * 8,
                                         e->get_light_intens_reduce(e));
                }
            }

            Tile* tile = this->get_tile(this, x, y);
            int   lr   = tile->get_light_radius(tile, this, x, y);

            if (lr > 0) {
                screen->render_light(screen, x * 16 + 8, y * 16 + 8, (lr + additionalRadius) * 8,
                                     tile->get_light_intens_reduce(tile, this, x, y));
            }
        }
    }

    screen->set_offset(screen, 0, 0);
}


/* The tile at (x, y); out of range gives rock, as in the original. */
PUBLIC Tile* level_get_tile(Level* this, int x, int y) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) return tile_tiles[TILE_ROCK];

    return tile_tiles[this->tiles[x + y * this->w]];
}


/* Replaces the tile and resets its data byte. Java: setTile(x, y, t, dataVal) */
PUBLIC void level_set_tile(Level* this, int x, int y, Tile* t, int dataVal) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) return;

    this->tiles[x + y * this->w] = (byte) t->id;
    this->data[x + y * this->w]  = (byte) dataVal;
}


/* The per-tile data byte: wheat growth, ore type, and so on. */
PUBLIC byte level_get_data(Level* this, int x, int y) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) return 0;

    return this->data[x + y * this->w];
}


/* Sets the data byte without touching the tile. */
PUBLIC void level_set_data(Level* this, int x, int y, int val) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) return;

    this->data[x + y * this->w] = (byte) val;
}


/*
 * Puts the entity in the bucket of the tile it stands on.
 *
 * Off the map there is no bucket: a spark the Air Wizard fires towards the edge
 * keeps flying until its time is up, and so can anything else that gets pushed
 * out. Such an entity is only in the level's list, and it has to say so:
 * tileX/tileY is the entity's record of the bucket it is in, and leaving the old
 * value there makes the next tick try to take it out of a bucket it already left,
 * once per tick per entity, which floods and stalls the game. Java keeps no such
 * record: it derives the old tile from the position before the tick, so
 * out-of-map costs nothing there.
 */
PUBLIC void level_insert_entity(Level* this, int x, int y, Entity* entity) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) {
        entity->tileX = entity->tileY = -1;
        return;
    }

    ArrayList** slot = &this->entitiesInTiles[x + y * this->w];

    if (!*slot) {
        *slot = new(ArrayList);
        arraylist_create(*slot);
    }

    (*slot)->add(*slot, entity);

    /* The entity remembers this: it is how it knows which bucket to leave. */
    entity->tileX = x;
    entity->tileY = y;
}


/*
 * Adds an entity to the level: initialises it, puts it in the list and
 * registers it in its bucket. From here the level owns the memory.
 */
PUBLIC void level_add(Level* this, Entity* entity) {
    entity->removed = false;

    this->entities.add(&this->entities, entity);
    entity_init(entity, this);

    this->insert_entity(this, entity->x >> 4, entity->y >> 4, entity);
}


/*
 * Removes the entity from the list and from its bucket.
 *
 * The bucket is taken from the entity's own record of it, not from its position:
 * the caller may well have moved it, or be about to, and the buckets are keyed by
 * where it was registered.
 */
PUBLIC void level_remove(Level* this, Entity* e) {
    this->entities.remove_element(&this->entities, e);

    if (e->tileX >= 0) {
        this->remove_entity(this, e->tileX, e->tileY, e);
        e->tileX = e->tileY = -1;
    }
}


/* Takes the entity out of the bucket of tile (x, y). */
PUBLIC void level_remove_entity(Level* this, int x, int y, Entity* entity) {
    if (x < 0 || y < 0 || x >= this->w || y >= this->h) return;

    ArrayList* bucket = this->entitiesInTiles[x + y * this->w];

    if (bucket) bucket->remove_element(bucket, entity);
}


/* Adds to `list` every entity whose box overlaps the given rectangle. */
PUBLIC void level_get_entities(Level* this, ArrayList* list, int x0, int y0, int x1, int y1) {
    int xt0 = (x0 >> 4) - 1;
    int yt0 = (y0 >> 4) - 1;
    int xt1 = (x1 >> 4) + 1;
    int yt1 = (y1 >> 4) + 1;

    for (int y = yt0; y <= yt1; ++y) {
        for (int x = xt0; x <= xt1; ++x) {
            if (x < 0 || y < 0 || x >= this->w || y >= this->h) continue;

            ArrayList* entities = this->entitiesInTiles[x + y * this->w];

            if (!entities) continue;

            for_each(Entity*, e, entities) {

                if (entity_intersects(e, x0, y0, x1, y1)) {
                    list->add(list, e);
                }
            }
        }
    }
}


/*
 * One level tick (Java: Level.tick): tick a scattering of random tiles,
 * tick every entity while compacting the list (the removed ones are freed
 * here), and try to spawn.
 *
 * Java draws yt with random.nextInt(w) rather than nextInt(h), which is a
 * typo in the original; this port uses h. It makes no difference in play,
 * because every level is square.
 */
PUBLIC void level_tick(Level* this) {
    this->try_spawn(this, 1);

    for (int i = 0; i < this->w * this->h / 50; ++i) {
        int xt = this->random.next_int(&this->random, this->w);
        int yt = this->random.next_int(&this->random, this->h);

        Tile* tile = this->get_tile(this, xt, yt);
        tile->tick(tile, this, xt, yt);
    }

    for (int i = 0; i < this->entities.size; ++i) {
        Entity* e = this->entities.elements[i];

        e->tick(e);

        if (e->removed) {
            this->entities.remove_at(&this->entities, i--);

            /*
             * The bucket was already cleared by entity_remove(), at the
             * tile the entity recorded when it was put in. Nothing to undo
             * here now, so this is where the old code went wrong: it
             * removed from the bucket of the position the entity had
             * *before* its last tick, which is not the bucket it is in if
             * the entity moved and was removed in the same tick.
             */
            e->tileX = e->tileY = -1;

            if (!instanceof(e, ENTITY_PLAYER)) {
                e->free(e);
                delete(e);
            }

        } else {
            int xt = e->x >> 4;
            int yt = e->y >> 4;

            if (e->tileX != xt || e->tileY != yt) {
                if (e->tileX >= 0) this->remove_entity(this, e->tileX, e->tileY, e);
                this->insert_entity(this, xt, yt, e);
            }
        }
    }
}


/*
 * Attempts `count` spawns while respecting the density: picks a slime or a
 * zombie at random, at a level drawn from the depth, and places it if
 * there is room.
 *
 * Java lets the mob go when findStartPos() fails, trusting the garbage
 * collector; this port has to free it, or every refused spawn would leak.
 */
PUBLIC void level_try_spawn(Level* this, int count) {
    Random* random = &this->random;

    for (int i = 0; i < count; ++i) {
        Mob* mob = null;

        int minLevel = 1;
        int maxLevel = 1;

        if (this->depth < 0) maxLevel = (-this->depth) + 1;
        if (this->depth > 0) minLevel = maxLevel = 4;

        int lvl = random->next_int(random, maxLevel - minLevel + 1) + minLevel;

        if (random->next_int(random, 2) == 0) {
            mob = (Mob*) new(Slime);
            slime_create((Slime*) mob, lvl);

        } else {
            mob = (Mob*) new(Zombie);
            zombie_create((Zombie*) mob, lvl);
        }

        if (mob->find_start_pos(mob, this)) {
            this->add(this, &mob->entity);

        } else {
            mob->entity.free(&mob->entity);
            delete(mob);
        }
    }
}


/* Destructor: frees the grids, the buckets and the entity list. */
PUBLIC void level_free(Level* this) {
    if (this->tiles) delete(this->tiles);
    if (this->data)  delete(this->data);

    if (this->entities.elements) {
        this->entities.free(&this->entities);
    }

    if (this->entitiesInTiles) {
        for (int i = 0; i < this->w * this->h; ++i) {
            ArrayList* list = this->entitiesInTiles[i];

            if (!list) continue;

            for_each(Entity*, e, list) {

                if (!instanceof(e, ENTITY_PLAYER)) {
                    e->free(e);
                    delete(e);
                }
            }

            list->free(list);
            delete(list);
        }

        delete(this->entitiesInTiles);
    }

    /*
     * Clear the methods, so that `free` doubles as the liveness flag it is
     * already tested as. world_reset_game() and the shutdown path both call this
     * through `if (levels[i].free)`, which only works if a freed level stops
     * looking alive: a second call would otherwise walk the buckets that
     * were just deleted and free them again.
     */
    memset(this, 0, sizeof(*this));
}
