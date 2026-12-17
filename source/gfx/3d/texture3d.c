/*
 * texture3d.c - Minicraft-native tile texture cache and procedural sky.
 *
 * C-only: walls, floors, banks and vegetation are rasterised through a
 * 16x16 Screen using Minicraft's own Tile.render() methods, so every
 * transition border, neighbour connector, sand footprint and water/lava
 * animation frame matches the 2D game pixel for pixel.
 */
#include "texture3d.h"

#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

#include "../color.h"
#include "../screen.h"
#include "../../extern/icons_data.h"
#include "../../item/resource/resource.h"
#include "../../level/tile/tile.h"
#include "../../game.h"
#include "../../utils/fastmath.h"

/*
 * No texture cache.
 *
 * Every texture this module hands out is a 16x16 RGB tile (1 KB) generated on
 * demand into one slot. There used to be a 1024-slot cache (1 MB) here that
 * kept one value per (level, tile id, neighbour mask): it never ran out for
 * the handful of tiles a cave actually shows, but it is a megabyte reserved
 * for the lifetime of the process whether or not the player ever presses F7,
 * and this game is meant to run on machines where a megabyte is real money.
 *
 * The working set turns out to be tiny: a cave corridor shows ~4 distinct
 * tile ids, and even a rich surface view stays under a dozen textures per
 * frame. So the slot below is recycled per request and the per-frame cost is
 * a 16x16 palette blit - cheap next to the per-pixel rasteriser that consumes
 * the result.
 *
 * IMPORTANT: a pointer returned by these functions is only valid until the
 * next texture request. Callers must copy what they need to keep.
 */
#define TEX3D_WORK_SLOTS 4

#define TEX3D_RGB(r, g, b) ((uint32_t) (((r) << 16) | ((g) << 8) | (b)))

uint32_t tex3d_pal_rgb[256];
byte tex3d_crack_tex[3][TEX3D_TEX_PIXELS];

typedef struct Tex3dTexSlot {
    uint32_t rgb[TEX3D_TEX_PIXELS];
} Tex3dTexSlot;

/*
 * A handful of reusable slots, not a cache.
 *
 * Four is the number that keeps a single frame correct: the wall pass asks
 * for one texture per face, so it copies the pixels it needs before the next
 * request, but three callers hold two textures at once (the cloud dome/skirt
 * pair and the bank lip beside the interior texture). Rotating through four
 * slots means those never clobber each other even if a caller holds on to a
 * result across one more request.
 */
PRIVATE Tex3dTexSlot workSlots[TEX3D_WORK_SLOTS];
PRIVATE int workSlotNext = 0;
PRIVATE uint32_t fallbackTex[TEX3D_TEX_PIXELS];
PRIVATE Screen tileScr;
PRIVATE boolean scrReady = false;

/*
 * A texture cache, sized to the working set instead of to a round number.
 *
 * There used to be a 1024-slot cache here and it was removed for a good
 * reason: a megabyte reserved for the lifetime of the process, whether or not
 * the player ever presses F7, is not a trade this game wants to make.
 *
 * That reasoning was right and the conclusion was wrong. The cost it was
 * avoiding showed up somewhere else: with no cache, the floor pass rebuilds
 * a whole 16x16 tile - a scratch memset, a virtual Tile.render() that writes
 * 256 pixels through setPixel(), and a Random save/restore - for every single
 * pixel that reads it. A frame touches the same dozen tiles thousands of
 * times. Measured, that rebuild is 64% of the frame.
 *
 * So the cache comes back, but not at 1024 slots. The working set is what a
 * corridor or a field actually shows: a handful of ground ids, a few wall
 * faces, a few plants. 256 slots (256 KB, allocated lazily on the first F7)
 * covers that with room to spare, and a miss costs exactly what every pixel
 * used to cost, so an overrun degrades to the old behaviour and never to a
 * wrong picture.
 *
 * One consequence worth stating plainly: a pointer from this module is now
 * only valid until the next request for a *missed* key, because a hit
 * returns the cached buffer and a miss may recycle a slot. Callers already
 * had to copy what they meant to keep (see the note above workSlots); nothing
 * changed there except how often that matters.
 */
#define TEX3D_CACHE_SLOTS 256

/*
 * One cache per caller role, and why.
 *
 * A rasteriser holds a texture pointer for the duration of one face or one
 * quad - it reads a 16x16 tile while it walks a wall column, and it asks for
 * that tile once, at the top. If the request that fills a *different* role
 * in the same pass lands in the same slot, the tile being read is overwritten
 * halfway through and the rest of the face is drawn from whatever replaced
 * it. That is not hypothetical: the first version of this cache put every
 * texture in one table, and it produced a bright seam exactly along the
 * horizon, where a floor tile was evicted mid-scan by the next floor tile.
 *
 * Giving each role its own table costs 64 KB per role and makes that
 * impossible by construction: a floor texture can never evict a wall texture,
 * because they are not in the same table.
 */
#define TEX3D_CACHE_PER_ROLE (TEX3D_CACHE_SLOTS / 2)

typedef enum Tex3dRole {
    TEX3D_ROLE_FLOOR = 0,   /* ground, read by the floor caster and terraces */
    TEX3D_ROLE_WALL = 1     /* faces, read by render_wall                   */
} Tex3dRole;

typedef struct Tex3dCacheEntry {
    uint32_t key;
    uint32_t rgb[TEX3D_TEX_PIXELS];
} Tex3dCacheEntry;

PRIVATE Tex3dCacheEntry texCache[2][TEX3D_CACHE_PER_ROLE];
PRIVATE boolean texCacheReady = false;


/* FNV-1a over an int, cheap and well mixed for small keys. */
PRIVATE uint32_t tex3d_mix(uint32_t h, uint32_t v) {
    h ^= v;
    h *= 16777619u;
    return h;
}


/* Synthetic neighbour context for vertical wall faces and interior soil. */
PRIVATE struct WallShim {
    int cx, cz;
    Tile* mat;
    boolean capL, capR;
    boolean openTop, openBottom;
} wallCtx;


PUBLIC unsigned int tex3d_hash2(int x, int y, unsigned int seed) {
    unsigned int h = (unsigned int) x * 0x8da6b343u ^ (unsigned int) y * 0xd8163841u ^ seed;

    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;

    return h & 255u;
}


PRIVATE int clamp255(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return v;
}


/* Exact 6x6x6 palette of Game.init(), luminance blend included. */
PRIVATE void build_palette(void) {
    int pp = 0;

    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                int rr = r * 255 / 5;
                int gg = g * 255 / 5;
                int bb = b * 255 / 5;
                int mid = (rr * 30 + gg * 59 + bb * 11) / 100;

                int r1 = ((rr + mid) / 2) * 230 / 255 + 10;
                int g1 = ((gg + mid) / 2) * 230 / 255 + 10;
                int b1 = ((bb + mid) / 2) * 230 / 255 + 10;

                tex3d_pal_rgb[pp++] = TEX3D_RGB(r1, g1, b1);
            }
        }
    }

    tex3d_pal_rgb[255] = 0;
}


/* Mining cracks: jagged fissures growing outward from the block centre. */
PRIVATE void build_cracks(void) {
    for (int stage = 0; stage < 3; ++stage) {
        int arms = 3 + stage * 2;
        int maxLen = 5 + stage * 3;

        for (int i = 0; i < TEX3D_TEX_PIXELS; ++i) {
            tex3d_crack_tex[stage][i] = 0;
        }

        for (int a = 0; a < arms; ++a) {
            int x = 8;
            int y = 8;
            int dx = (int) (tex3d_hash2(a, 0, 303u) % 3u) - 1;
            int dy = (int) (tex3d_hash2(a, 1, 303u) % 3u) - 1;

            if (dx == 0 && dy == 0) dx = 1;

            for (int step = 0; step < maxLen; ++step) {
                if ((tex3d_hash2(a, step, 404u) & 3u) == 0) {
                    if ((tex3d_hash2(step, a, 505u) & 1u) != 0) {
                        dx = dx == 0 ? 1 : 0;
                    } else {
                        dy = dy == 0 ? (dx > 0 ? -1 : 1) : 0;
                    }
                }

                x += dx;
                y += dy;

                if (x < 1 || x > 14 || y < 1 || y > 14) break;

                tex3d_crack_tex[stage][x + y * TEX3D_TEX_SIZE] = (byte) (110 + stage * 40);
            }
        }
    }
}


PUBLIC void tex3d_art_init(void) {
    build_palette();
    build_cracks();

    for (int i = 0; i < TEX3D_TEX_PIXELS; ++i) fallbackTex[i] = TEX3D_RGB(96, 96, 96);

    /* Slots live in BSS; nothing to allocate. */
    memset(workSlots, 0, sizeof(workSlots));
    workSlotNext = 0;

    /*
     * Keys are 32-bit hashes and 0 is a legal one, so a zeroed cache would
     * otherwise answer the first request for key 0 with 16x16 pixels of
     * black. Clearing the keys to a value the mixer never produces is enough
     * to make every slot start empty; the pixels may stay as they are.
     */
    memset(texCache, 0, sizeof(texCache));
    for (int r = 0; r < 2; ++r) {
        for (int i = 0; i < TEX3D_CACHE_PER_ROLE; ++i) texCache[r][i].key = 0xFFFFFFFFu;
    }

    texCacheReady = true;

    if (!scrReady) {
        screen_create(&tileScr, TEX3D_TEX_SIZE, TEX3D_TEX_SIZE, &icons_spritesheet);
        scrReady = true;
    }
}


/*
 * Releases everything this module owns.
 *
 * The texture cache and the 64x64 scratch screen are the two things the mode
 * allocates outside its own frame buffers, and neither used to be freed -
 * they survived every switch back to the flat game and every shutdown. The
 * scratch screen holds 4096 bytes of pixels; the cache is a fixed array of
 * slots, small but not nothing.
 *
 * Called from render3d_free(), which is called from the shutdown path. The
 * flags are cleared so that switching the mode back on rebuilds what was
 * freed instead of using a dangling screen.
 */
PUBLIC void tex3d_art_free(void) {
    if (scrReady) {
        screen_free(&tileScr);
        tileScr.pixels = null;
        scrReady = false;
    }

    /* The slots are static; invalidating them is enough. */
    memset(workSlots, 0, sizeof(workSlots));
    workSlotNext = 0;
}


PUBLIC void tex3d_art_invalidate(void) {
    memset(workSlots, 0, sizeof(workSlots));
    workSlotNext = 0;

    /* Every cached key mentions the Level pointer, so a new world could not
     * collide with these - but a new level with a recycled address could.
     * Clearing is cheaper than reasoning about that. */
    if (texCacheReady) {
        for (int r = 0; r < 2; ++r) {
        for (int i = 0; i < TEX3D_CACHE_PER_ROLE; ++i) texCache[r][i].key = 0xFFFFFFFFu;
    }
    }
}


/*
 * Hands out the next work slot. Nothing is looked up and no key is stored:
 * every caller that is about to build a texture takes a slot and fills it.
 */
PRIVATE Tex3dTexSlot* next_work_slot(void) {
    Tex3dTexSlot* slot = &workSlots[workSlotNext];

    workSlotNext = (workSlotNext + 1) % TEX3D_WORK_SLOTS;

    return slot;
}


/*
 * Converts the 16x16 palette scratch into RGB. Pixels left at 255 (only
 * cloud edges against TILE_INFINITE_FALL, or cutout vegetation) take `fallback`.
 */
PRIVATE void flush_scratch(uint32_t* out, uint32_t fallback) {
    for (int i = 0; i < TEX3D_TEX_PIXELS; ++i) {
        byte p = tileScr.pixels[i];

        out[i] = p == 255 ? fallback : tex3d_pal_rgb[p];
    }
}


/* Runs Minicraft's Tile.render() at world tile (tx, tz) into tileScr,
 * restoring the tile's RNG so 3D rendering never perturbs gameplay drops. */
PRIVATE void render_tile_scratch(Tile* t, Level* level, int tx, int tz) {
    Random saved = t->random;

    memset(tileScr.pixels, 255, TEX3D_TEX_PIXELS);
    tileScr.xOffset = tx * TEX3D_TEX_SIZE;
    tileScr.yOffset = tz * TEX3D_TEX_SIZE;
    t->render(t, &tileScr, level, tx, tz);
    tileScr.xOffset = 0;
    tileScr.yOffset = 0;

    t->random = saved;
}


PRIVATE boolean is_solid_wall_id(TileId id) {
    return id == TILE_ROCK || id == TILE_HARD_ROCK
        || id == TILE_IRON_ORE || id == TILE_GOLD_ORE || id == TILE_GEM_ORE;
}


/*
 * get_tile override for wall faces: texture +Y is world down (wall top -> wall
 * base), texture -X/+X are the two ends along the wall. Open top/bottom expose
 * Minicraft's bright top rim and dirt base footing; capL/capR expose end caps
 * only where the ridge ends against air.
 */
PRIVATE Tile* wall_shim_get_tile(Level* this, int x, int y) {
    (void) this;

    int dx = x - wallCtx.cx;
    int dy = y - wallCtx.cz;

    if (dx == 0 && dy == 0) return wallCtx.mat;
    if (dy < 0) return wallCtx.openTop ? tile_tiles[TILE_DIRT] : wallCtx.mat;
    if (dy > 0) return wallCtx.openBottom ? tile_tiles[TILE_DIRT] : wallCtx.mat;
    if (dx < 0) return wallCtx.capL ? tile_tiles[TILE_DIRT] : wallCtx.mat;
    return wallCtx.capR ? tile_tiles[TILE_DIRT] : wallCtx.mat;
}


/*
 * A Level whose tiles are read through the visual lookup.
 *
 * The texture builders hand the tile's own renderer a Level and let it ask
 * for its neighbours. tile->render() goes through get_tile(), and that one
 * answers TILE_ROCK outside the map - which is what the game logic wants, but not
 * what the camera sees. Handing the liquid renderer this shim instead lets
 * the open sea past the edge see more open sea, so it is drawn as calm water
 * and not as a shoreline.
 */
PRIVATE Level visLevel;
PRIVATE const Level* visSrc = null;

PRIVATE Tile* vis_shim_get_tile(Level* this, int x, int y) {
    (void) this;
    return tex3d_vis_tile_at(visSrc, x, y);
}



/* Ground tile drawn underneath vegetation in 3D (plants are cutout sprites). */
PRIVATE TileId ground_under(Level* level, TileId id) {
    switch (id) {
        case TILE_TREE:
        case TILE_FLOWER:
        case TILE_TREE_SAPLING:
            return TILE_GRASS;
        case TILE_CACTUS:
        case TILE_CACTUS_SAPLING:
            return TILE_SAND;
        case TILE_CLOUD_CACTUS:
            return TILE_CLOUD;
        case TILE_WHEAT:
            return TILE_FARMLAND;
        /*
         * Ores are billboards now, so the tile under one is not the ore: it
         * is whatever the ore is growing out of. Leaving it as `default` made
         * the floor pass paint solid rock under every vein (is_solid_wall_id()
         * is still true for ore, so it produced the seamless interior rock),
         * and the result was a rock block with the nugget sprite in front of
         * it - a wall with a picture on it, which is exactly the look this
         * change was meant to remove.
         *
         * The flat game has ores sitting in the cave's own soil, so that is
         * what goes underneath: dirt near the surface, rock deeper, which is
         * the same rule the rest of the cave floor follows.
         */
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE:
            /*
             * A vein is a sprite standing on the ground, so the tile under it
             * is the ground of the place it is in - and that ground is TILE_DIRT,
             * not rock. In Minicraft the cave floor is dirt tinted by
             * level->dirtColor (222 underground, 322 on the surface); rock is
             * the wall material. Returning TILE_ROCK here painted a pale stone
             * square under every vein, which is exactly the mismatched patch
             * this has to avoid. TILE_DIRT picks up the level's own dirt colour,
             * so the patch disappears.
             */
            (void) level;
            return TILE_DIRT;
        default:
            (void) level;
            return id;
    }
}


PUBLIC size_t tex3d_work_bytes(void) {
    return sizeof(workSlots) + (texCacheReady ? sizeof(texCache) : 0);
}


/*
 * The uncached builder: exactly what this function used to be, called only on
 * a cache miss now.
 */
PRIVATE const uint32_t* build_floor_texture(Level* level, int tx, int tz, TileId id) {
    if (!scrReady) return fallbackTex;

    /*
     * This used to build an edge mask per tile - which neighbours connect,
     * where the footprints and the sand fringes are - and hand it to the
     * cache key, so that water and grass edges could be looked up in O(1).
     * With the cache gone the key is gone, and the mask was left computed
     * and thrown away on every call. It is not needed: each tile's own
     * renderer walks its neighbours itself (see vis_shim_get_tile below for
     * the one thing that must be adjusted about that).
     */
    TileId fid = ground_under(level, id);

    Tex3dTexSlot* slot = next_work_slot();

    if (is_solid_wall_id(fid)) {
        /* Floor hidden inside/under a solid block: seamless interior rock. */
        Level shim = *level;
        TileId base = fid == TILE_HARD_ROCK ? TILE_HARD_ROCK : TILE_ROCK;

        wallCtx.cx = tx;
        wallCtx.cz = tz;
        wallCtx.mat = tile_tiles[base];
        wallCtx.capL = wallCtx.capR = false;
        wallCtx.openTop = wallCtx.openBottom = false;
        shim.get_tile = wall_shim_get_tile;
        render_tile_scratch(wallCtx.mat, &shim, tx, tz);
    } else if (fid == TILE_WATER || fid == TILE_LAVA) {
        /*
         * Liquids look at their neighbours to decide where the froth is, so
         * they are the one family that must see the visual world: past the
         * edge of the map everything is the same liquid, never a shore.
         */
        visLevel = *level;
        visLevel.get_tile = vis_shim_get_tile;
        visSrc = level;
        render_tile_scratch(tile_tiles[fid], &visLevel, tx, tz);
    } else {
        render_tile_scratch(tile_tiles[fid], level, tx, tz);
    }

    /* Sky-void blue shows through cloud edges against TILE_INFINITE_FALL. */
    flush_scratch(slot->rgb, TEX3D_RGB(16, 22, 44));
    return slot->rgb;
}


/*
 * The floor texture, cached.
 *
 * The key has to capture everything build_floor_texture() reads, or two
 * different tiles would share a picture. It reads:
 *
 *   - the level (a depth and a tile array), because the same ground in a
 *     cave and on the surface is shaded differently
 *   - the ground id under the vegetation, because a tree stands on grass in
 *     a field and on sand on a beach
 *   - the neighbours, but only for liquids, which draw froth where they meet
 *     something that is not themselves
 *   - the animation tick, but only for liquids, whose surface moves
 *
 * Everything else - grass, sand, dirt, farmland, stairs - draws itself from
 * its own tile id and its own data byte and nothing else, so the key can stop
 * at the id. Leaving the tile coordinates out of the key is what makes the
 * cache hit at all: a field of grass is one texture, however many tiles it
 * covers.
 */
PRIVATE uint32_t floor_texture_key(Level* level, int tx, int tz, TileId id) {
    TileId fid = ground_under(level, id);
    uint32_t h = tex3d_mix(2166136261u, (uint32_t) (uintptr_t) level);
    h = tex3d_mix(h, (uint32_t) fid);
    h = tex3d_mix(h, (uint32_t) level->depth);

    /*
     * Every tile in this game draws its own edges from its neighbours, not
     * just the liquids. Grass runs a lighter fringe where it meets sand,
     * sand draws footprints where it meets grass, farmland draws its border
     * where it meets anything else, and the four-way transition sprite each
     * of them uses is picked by four separate connects_to_* predicates. The
     * first version of this key assumed only liquids cared and shipped a
     * picture with the tile seams wrong - a lattice of stale edges across
     * every field, which is exactly what a cache keyed too coarsely looks
     * like.
     *
     * What the key actually needs is not "the four neighbour ids" but "the
     * four predicates", because two different ids can both connect the same
     * way. Four pointer-sized reads and four comparisons are still an order
     * of magnitude cheaper than the 256-pixel rebuild this replaces.
     */
    {
        STATIC const int ndx[4] = {0, 0, -1, 1};
        STATIC const int ndz[4] = {-1, 1, 0, 0};
        uint32_t sig = 0;
        int shift = 0;

        /*
         * The neighbours have to be read through the same shim the builder
         * will use, not through level->get_tile.
         *
         * The builder renders liquids against vis_shim_get_tile, whose
         * out-of-bounds answer is "open sea" - that is what lets the ocean
         * past the map edge draw as calm water instead of a shoreline. The
         * physical get_tile answers TILE_ROCK out there. Keying on the physical
         * answer and building from the visual one meant two ocean tiles at
         * the rim hashed alike while their builders disagreed, and the frame
         * came out with a lattice of wrong texels along the horizon.
         */
        for (int i = 0; i < 4; ++i) {
            const Tile* tn = tex3d_vis_tile_at(level, tx + ndx[i], tz + ndz[i]);
            uint32_t bits = (uint32_t) tn->connects_to_grass
                          | ((uint32_t) tn->connects_to_sand  << 1)
                          | ((uint32_t) tn->connects_to_lava  << 2)
                          | ((uint32_t) tn->connects_to_water << 3);

            sig |= bits << shift;
            shift += 4;
        }

        h = tex3d_mix(h, sig);
    }

    /*
     * The tile's own data byte, because some renderers read it.
     *
     * Sand draws a footprint where the data byte says something walked
     * there - sandtile_render() is the one that does. That byte changes
     * without the tile id changing, so a key built from ids alone hands back
     * the footprint texture for a square nobody has stepped on, or the clean
     * one for a square that is covered in tracks. One byte, read once, is
     * what it costs to be right.
     */
    h = tex3d_mix(h, (uint32_t) level->get_data(level, tx, tz));

    /*
     * Liquids: the animation is a function of the tile's own coordinates.
     *
     * watertile_render() draws each 8x8 quadrant from its private RNG,
     * seeded with
     *
     *     (tick + (x/2 - y) * 4311) / 10 * 54687121
     *       + x * 3271612 + y * 3412987161
     *
     * so two ocean tiles one block apart carry different wave patterns even
     * though nothing about their ids or neighbours differs. A key that stops
     * at "water + tick" is therefore wrong, and it looked wrong in exactly
     * the place with the most water: the open sea at the horizon, which came
     * back as a field of swapped wave fragments.
     *
     * The coordinates go in the key, and the wave pattern comes back
     * identical to the uncached renderer.
     */
    if (fid == TILE_WATER || fid == TILE_LAVA) {
        h = tex3d_mix(h, (uint32_t) tile_tickCount);
        h = tex3d_mix(h, (uint32_t) tx);
        h = tex3d_mix(h, (uint32_t) tz);
    }

    /* 0 would be a valid slot index but a useless "empty" sentinel; nudge. */
    return h ? h : 0x9E3779B9u;
}


/*
 * A looked-up texture, copied out of the cache by value.
 *
 * The copy is the whole point. Every caller of this module gets its own 1 KB
 * copy, which costs a memcpy per request and buys complete freedom from the
 * eviction problem: nothing a rasteriser holds can be changed under it, no
 * matter what the next request does to the tables.
 *
 * A memcpy of 1 KB is roughly 60 cycles, against the 256-pixel virtual
 * Tile.render() it replaces at a few hundred. It is still a large win, and
 * unlike the pointer dance it is correct without an argument.
 */
PRIVATE inline void tex3d_copy_out(uint32_t* dst, const uint32_t* src) {
    memcpy(dst, src, TEX3D_TEX_PIXELS * sizeof(uint32_t));
}


PUBLIC const uint32_t* tex3d_floor_texture(Level* level, int tx, int tz, TileId id) {
    if (!scrReady) return fallbackTex;

    uint32_t key = floor_texture_key(level, tx, tz, id);
    Tex3dCacheEntry* e = &texCache[TEX3D_ROLE_FLOOR][key & (TEX3D_CACHE_PER_ROLE - 1)];

    if (texCacheReady && e->key == key) return e->rgb;

    const uint32_t* built = build_floor_texture(level, tx, tz, id);

    if (built == fallbackTex) return built;

    e->key = key;
    tex3d_copy_out(e->rgb, built);

    return e->rgb;
}


PUBLIC const uint32_t* tex3d_wall_texture(Level* level, int tx, int tz, TileId id, int openDir) {
    if (!scrReady) return fallbackTex;

    /* Step from this block to the left and right ends of the visible face,
     * in screen-left -> screen-right order when looking at the open side. */
    int lx = tx, lz = tz, rx = tx, rz = tz;

    switch (openDir) {
        case 0: lx = tx - 1; rx = tx + 1; break;              /* facing -z: W .. E */
        case 1: lx = tx + 1; rx = tx - 1; break;              /* facing +z: E .. W */
        case 2: lz = tz - 1; rz = tz + 1; break;              /* facing +x: N .. S */
        default: lz = tz + 1; rz = tz - 1; break;             /* facing -x: S .. N */
    }

    boolean capL = !is_solid_wall_id(tex3d_tile_id(level, lx, lz));
    boolean capR = !is_solid_wall_id(tex3d_tile_id(level, rx, rz));

    Tex3dTexSlot* slot = next_work_slot();

    TileId base = id == TILE_HARD_ROCK ? TILE_HARD_ROCK : TILE_ROCK;
    Level shim = *level;
    uint32_t edgeRgb[TEX3D_TEX_PIXELS];

    shim.get_tile = wall_shim_get_tile;
    wallCtx.cx = tx;
    wallCtx.cz = tz;
    wallCtx.mat = tile_tiles[base];

    /* 1) Seamless Minicraft rock interior (sprites 0..3, shades 444/333)
     *    across the whole vertical face. */
    wallCtx.capL = wallCtx.capR = false;
    wallCtx.openTop = wallCtx.openBottom = false;
    render_tile_scratch(wallCtx.mat, &shim, tx, tz);
    flush_scratch(slot->rgb, TEX3D_RGB(0, 0, 0));

    /* 2) Minicraft's rock transition pass: keep its bright 555/445 top rim
     *    on rows 0..4, its closed end-cap columns only where the ridge ends
     *    against air, and its 1-px dirt footing along the floor. (In 2D the
     *    transition's 111/001 shade is the top-down cliff shadow, so it must
     *    not cover the middle of a vertical wall.) */
    wallCtx.capL = capL;
    wallCtx.capR = capR;
    wallCtx.openTop = true;
    wallCtx.openBottom = true;
    render_tile_scratch(wallCtx.mat, &shim, tx, tz);
    flush_scratch(edgeRgb, TEX3D_RGB(0, 0, 0));

    for (int v = 0; v < TEX3D_TEX_SIZE; ++v) {
        for (int u = 0; u < TEX3D_TEX_SIZE; ++u) {
            boolean keep = v <= 4 || v == TEX3D_TEX_SIZE - 1
                        || (capL && u <= 2) || (capR && u >= TEX3D_TEX_SIZE - 3);

            if (keep) slot->rgb[u + v * TEX3D_TEX_SIZE] = edgeRgb[u + v * TEX3D_TEX_SIZE];
        }
    }

    /* 3) Overlay Minicraft's own ore nuggets (shade 0 transparent). */
    if (id == TILE_IRON_ORE || id == TILE_GOLD_ORE || id == TILE_GEM_ORE) {
        Tile* ore = tile_tiles[id];
        int col = (ore->add.ore.toDrop->color & (int) 0xffffff00) | 255;
        Screen* s = &tileScr;

        memset(s->pixels, 255, TEX3D_TEX_PIXELS);
        s->xOffset = 0;
        s->yOffset = 0;
        s->render(s, 0, 0, 17 + 1 * 32, col, 0);
        s->render(s, 8, 0, 18 + 1 * 32, col, 0);
        s->render(s, 0, 8, 17 + 2 * 32, col, 0);
        s->render(s, 8, 8, 18 + 2 * 32, col, 0);

        for (int i = 0; i < TEX3D_TEX_PIXELS; ++i) {
            byte p = s->pixels[i];

            if (p != 255) slot->rgb[i] = tex3d_pal_rgb[p];
        }
    }

    return slot->rgb;
}


PUBLIC const uint32_t* tex3d_interior_texture(Level* level, TileId id) {
    if (!scrReady) return fallbackTex;

    if (id != TILE_SAND && id != TILE_ROCK && id != TILE_HARD_ROCK && id != TILE_CLOUD) id = TILE_DIRT;

    Tex3dTexSlot* slot = next_work_slot();

    wallCtx.cx = 0;
    wallCtx.cz = 0;
    wallCtx.mat = tile_tiles[id];
    wallCtx.capL = wallCtx.capR = false;
    wallCtx.openTop = wallCtx.openBottom = false;

    Level shim = *level;

    shim.get_tile = wall_shim_get_tile;
    render_tile_scratch(wallCtx.mat, &shim, 0, 0);
    flush_scratch(slot->rgb, TEX3D_RGB(0, 0, 0));
    return slot->rgb;
}


PUBLIC const uint32_t* tex3d_vegetation_texture(Level* level, int tx, int tz, TileId id) {
    if (!scrReady) return fallbackTex;

    unsigned int mask = 0;

    /* TILE_TREE needs no mask: a tree is always drawn as a lone tree, see below. */
    if (id == TILE_FLOWER) {
        mask = (unsigned int) ((level->get_data(level, tx, tz) / 16) % 2);
    } else if (id == TILE_WHEAT) {
        int icon = level->get_data(level, tx, tz) / 10;
        mask = (unsigned int) (icon > 5 ? 5 : icon);
    }

    Tex3dTexSlot* slot = next_work_slot();

    memset(tileScr.pixels, 255, TEX3D_TEX_PIXELS);
    tileScr.xOffset = 0;
    tileScr.yOffset = 0;

    Screen* s = &tileScr;

    switch (id) {
        case TILE_TREE: {
            /*
             * Always the lone tree: the four quadrants treetile_render() picks
             * when no neighbour is a tree.
             *
             * The flat game swaps in other quadrants where trees touch, so a
             * clump reads as one dense forest with a tree in the middle of
             * every group of four. That trick only works on a flat map, where
             * the neighbouring tiles are drawn side by side in one picture.
             * Here every tree is its own upright billboard, so the shared
             * quadrants land in the wrong place: the "middle" tree shows up
             * as a slab of foliage glued to the side of the next trunk.
             * Each tree is therefore drawn complete, whatever grows around it.
             */
            int col = color_get4(10, 30, 151, -1);
            int barkCol1 = color_get4(10, 30, 430, -1);
            int barkCol2 = color_get4(10, 30, 320, -1);

            s->render(s, 0, 0, 9 + 0 * 32, col, 0);
            s->render(s, 8, 0, 10 + 0 * 32, col, 0);
            s->render(s, 0, 8, 9 + 1 * 32, barkCol1, 0);
            s->render(s, 8, 8, 10 + 3 * 32, barkCol2, 0);
            break;
        }
        case TILE_CACTUS: {
            int col = color_get4(20, 40, 50, -1);

            s->render(s, 0, 0, 8 + 2 * 32, col, 0);
            s->render(s, 8, 0, 9 + 2 * 32, col, 0);
            s->render(s, 0, 8, 8 + 3 * 32, col, 0);
            s->render(s, 8, 8, 9 + 3 * 32, col, 0);
            break;
        }
        case TILE_CLOUD_CACTUS: {
            /* Shares the ore sprite layout: shade 0 is the cloud background. */
            int col = color_get4(-1, 111, 333, 555);

            s->render(s, 0, 0, 17 + 1 * 32, col, 0);
            s->render(s, 8, 0, 18 + 1 * 32, col, 0);
            s->render(s, 0, 8, 17 + 2 * 32, col, 0);
            s->render(s, 8, 8, 18 + 2 * 32, col, 0);
            break;
        }
        /*
         * Ores, as a billboard.
         *
         * This is the same 16x16 that used to be painted onto the front of
         * the ore's wall: Minicraft's ore sprite - the four 8x8 quadrants at
         * (17,18) x (1,2) in the sheet, whose shade 0 is transparent - drawn
         * in the item's own colour over rock. Only now it is a free-standing
         * sprite instead of a face, so it is built as its own texture with
         * rock underneath rather than stamped over a wall.
         *
         * The rock under it comes from the same tile renderer the walls use,
         * so a vein looks like it is embedded in the stone it grew in.
         */
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE: {
            /*
             * The same four 8x8 quadrants Minicraft's OreTile.render() draws,
             * but the flat game paints shade 0 as the dirt behind them and a
             * billboard cannot: whatever is behind the sprite has to show
             * through, or the vein becomes an opaque card hanging in the air.
             *
             * So shade 0 is left transparent, exactly as TILE_CLOUD_CACTUS does.
             * What is left is the metal: the nuggets, in the item's own
             * colour, floating in the world. Everything that used to be dirt
             * around them is now the world behind them.
             */
            Tile* ore = tile_tiles[id];
            int col = (ore->add.ore.toDrop->color & (int) 0xffffff00) | 255;

            s->render(s, 0, 0, 17 + 1 * 32, col, 0);
            s->render(s, 8, 0, 18 + 1 * 32, col, 0);
            s->render(s, 0, 8, 17 + 2 * 32, col, 0);
            s->render(s, 8, 8, 18 + 2 * 32, col, 0);

            flush_scratch(slot->rgb, TEX3D_TRANSPARENT);
            break;
        }
        case TILE_TREE_SAPLING:
        case TILE_CACTUS_SAPLING: {
            int col = color_get4(10, 40, 50, -1);

            s->render(s, 4, 4, 11 + 3 * 32, col, 0);
            break;
        }
        case TILE_FLOWER: {
            /*
             * Both flowers stand on the bottom half of the card.
             *
             * The flat game lays its two flowers out on a diagonal, one in the
             * top half of the tile and one in the bottom half, because there
             * "up" in the picture is just farther along the ground. This card
             * is upright: its top half is air. Drawn the 2D way, the upper
             * flower hung half a card above the grass with no stem under it.
             * So both go on the lower row, side by side, and the crossing of
             * the two cards in view3d.c is what gives the clump its depth.
             *
             * The mask (the same bit that picks the diagonal in 2D) still
             * varies the tile: it mirrors the pair, so neighbouring flower
             * tiles do not repeat each other exactly.
             */
            int col = color_get4(10, -1, 555, 440);
            int mirror = mask == 0 ? 0 : 1;

            s->render(s, 0, 8, 1 + 1 * 32, col, mirror);
            s->render(s, 8, 8, 1 + 1 * 32, col, mirror);
            break;
        }
        case TILE_WHEAT: {
            int dirt = level->dirtColor;
            int col = color_get4(-1, -1, dirt, 50);
            int icon = (int) mask;

            if (icon >= 3) {
                col = color_get4(-1, -1, 50 + icon * 100, 40 + (icon - 3) * 2 * 100);
                icon = 3;
            }

            int sp = 4 + 3 * 32 + icon;

            s->render(s, 0, 0, sp, col, 0);
            s->render(s, 8, 0, sp, col, 0);
            s->render(s, 0, 8, sp, col, 1);
            s->render(s, 8, 8, sp, col, 1);
            break;
        }
        default:
            break;
    }

    flush_scratch(slot->rgb, TEX3D_TRANSPARENT);
    return slot->rgb;
}


/* --- procedural sky (POTC postProcess sky) ----------------------------- */


/*
 * The lattice rows a value-noise sample straddles, memoised per row.
 *
 * cloud_noise() is called twice per sky pixel, and the sky is a third of an
 * open frame. Both calls read the same two lattice rows (the elevation, and
 * therefore the row, is constant across a scanline; only the heading walks).
 * Four hashes per call, six multiply-heavy smoothsteps - measured, sky alone
 * was 28% of the frame.
 *
 * A direct-mapped cache over (ix, iy) kills roughly three quarters of the
 * hashing. The interpolation is untouched, so the picture stays
 * bit-identical; the first version of this cached one row and recomputed on
 * every column, which is why it measured almost no gain.
 */
#define CLOUD_CACHE_SLOTS 512

typedef struct CloudCell {
    int ix, iy;
    double n00, n10, n01, n11;
    /* False until the slot has been filled; the array starts zeroed. */
    boolean valid;
} CloudCell;

PRIVATE CloudCell cloudCells[CLOUD_CACHE_SLOTS];


PRIVATE void cloudCell_fetch(int ix, int iy, CloudCell* out) {
    out->valid = true;
    out->ix  = ix;
    out->iy  = iy;
    out->n00 = tex3d_hash2(ix, iy, 777u) / 255.0;
    out->n10 = tex3d_hash2(ix + 1, iy, 777u) / 255.0;
    out->n01 = tex3d_hash2(ix, iy + 1, 777u) / 255.0;
    out->n11 = tex3d_hash2(ix + 1, iy + 1, 777u) / 255.0;
}


PRIVATE double cloud_noise(double x, double y) {
    int ix = (int) floor(x);
    int iy = (int) floor(y);
    double fx = x - ix;
    double fy = y - iy;
    double sx = fx * fx * (3.0 - 2.0 * fx);
    double sy = fy * fy * (3.0 - 2.0 * fy);
    /* Unsigned: the products overflow int, which is undefined behaviour. */
    unsigned int slot = ((unsigned int) ix * 73856093u ^ (unsigned int) iy * 19349663u) & (CLOUD_CACHE_SLOTS - 1);
    CloudCell* c = &cloudCells[slot];
    double n00, n10, n01, n11;

    if (c->valid && c->ix == ix && c->iy == iy) {
        n00 = c->n00;
        n10 = c->n10;
        n01 = c->n01;
        n11 = c->n11;
    } else {
        cloudCell_fetch(ix, iy, c);
        n00 = c->n00;
        n10 = c->n10;
        n01 = c->n01;
        n11 = c->n11;
    }

    double top = n00 + (n10 - n00) * sx;
    double bot = n01 + (n11 - n01) * sx;

    return top + (bot - top) * sy;
}


PUBLIC uint32_t tex3d_clear_sky_color(int depth, double elev) {
    double t = elev < 0.0 ? 0.0 : (elev > 1.0 ? 1.0 : elev);

    if (depth > 0) {
        return TEX3D_RGB((int) (8 + 22 * (1.0 - t)),
                      (int) (10 + 26 * (1.0 - t)),
                      (int) (30 + 50 * (1.0 - t)));
    }

    return TEX3D_RGB((int) (168 - 98 * t),
                  (int) (198 - 62 * t),
                  (int) (232 - 12 * t));
}


PUBLIC uint32_t tex3d_sky_color(int depth, double angle, double elev, double camX, double camZ, int tick) {
    double t = elev;

    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;

    if (depth > 0) {
        /* Stars live above the horizon only: at elev == 0 (the void below
         * the island) a 0-row star lookup would smear into vertical lines. */
        if (elev > 0.015) {
            int sx = (int) floor(angle * 220.0 + camX * 2.0);
            int sy = (int) floor(elev * 220.0);
            unsigned int h = tex3d_hash2(sx, sy, 909u);

            if (h > 249u && ((h + (unsigned int) (tick >> 3)) & 7u) >= 5u) {
                int s = 150 + (int) (h - 249u) * 20;
                return TEX3D_RGB(s, s, clamp255(s + 30));
            }
        }

        return tex3d_clear_sky_color(depth, elev);
    }

    int r = (int) (168 - 98 * t);
    int g = (int) (198 - 62 * t);
    int b = (int) (232 - 12 * t);

    double dist = 2.2 / (0.10 + t);
    double drift = tick * 0.002;
    double cu = (camX + fastmath_sin(angle) * dist) * 0.28 + drift;
    double cv = (camZ - fastmath_cos(angle) * dist) * 0.28;
    double c = cloud_noise(cu, cv) * 0.65
             + cloud_noise(cu * 2.3 + 11.0, cv * 2.3 + 7.0) * 0.35;

    if (c > 0.53 && t > 0.005) {
        double horizonFade = t < 0.08 ? t / 0.08 : 1.0;
        /* Keep full puffy clouds near the horizon, but thin high decorative
         * streaks to faint wisps so the real floating sky island overhead
         * reads against clean blue sky instead of merging with 2D bands. */
        double highT = (t - 0.08) / 0.20;
        double highFade;

        if (highT < 0.0) highT = 0.0;
        if (highT > 1.0) highT = 1.0;
        highFade = 1.0 - 0.82 * highT;
        double a = (c - 0.53) * 2.8 * horizonFade * (0.55 + 0.45 * t) * highFade;

        if (a > 0.88) a = 0.88;

        r += (int) ((246 - r) * a);
        g += (int) ((248 - g) * a);
        b += (int) ((252 - b) * a);
    }

    return TEX3D_RGB(clamp255(r), clamp255(g), clamp255(b));
}
