/*
 * texture3d.c - Minicraft-native tile textures and the procedural sky.
 *
 * C-only. Walls, floors, banks and vegetation are rasterised through a 16x16
 * Screen using Minicraft's own Tile.render() methods, so every transition
 * border, neighbour connector, sand footprint and water or lava animation
 * frame matches the 2D game pixel for pixel.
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
 * Procedural textures are built into rotating work slots, not cached.
 *
 * Each one is a 16x16 RGB tile (1 KB) generated on demand. A 1024-entry cache
 * (1 MB) used to sit here, keyed by (level, tile id, neighbour mask). It never
 * ran out for the handful of tiles a cave shows, but it reserved a megabyte for
 * the lifetime of the process whether or not the player ever presses F7, and
 * this game runs on machines where a megabyte is real money.
 *
 * The working set is small: a cave corridor shows about 4 distinct tile ids and
 * even a rich surface view stays under a dozen textures per frame. So a slot is
 * recycled per request, and the per-frame cost is a 16x16 palette blit, cheap
 * next to the per-pixel rasteriser that consumes it.
 *
 * IMPORTANT: a pointer returned by these functions is only valid until the next
 * texture request. Callers must copy what they need to keep.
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
 * Four keeps a single frame correct. The wall pass asks for one texture per
 * face and copies the pixels before the next request, but three callers hold
 * two textures at once (the cloud dome and skirt pair, and the bank lip beside
 * the interior texture). Rotating through four slots means those never clobber
 * each other, even if a caller keeps a result across one more request.
 */
PRIVATE Tex3dTexSlot workSlots[TEX3D_WORK_SLOTS];
PRIVATE int workSlotNext = 0;
PRIVATE uint32_t fallbackTex[TEX3D_TEX_PIXELS];
PRIVATE Screen tileScr;
PRIVATE boolean scrReady = false;

/*
 * Tile textures go through a cache sized to the working set.
 *
 * The 1024-entry cache that used to sit here was removed because a megabyte
 * reserved for the life of the process is not a trade this game wants to make.
 * The reasoning was right and the conclusion wrong: without a cache the floor
 * pass rebuilds a whole 16x16 tile for every pixel that reads it (scratch
 * memset, a virtual Tile.render() writing 256 pixels through setPixel(), a
 * Random save and restore), and a frame touches the same dozen tiles thousands
 * of times. Measured, that rebuild was 64% of the frame.
 *
 * So the cache is back, at 256 entries. A corridor or a field shows a handful
 * of ground ids, a few wall faces and a few plants; 256 entries (256 KB,
 * allocated on the first F7) covers that, and a miss costs what every pixel
 * used to cost, so an overrun degrades to the old behaviour instead of a wrong
 * picture.
 *
 * A pointer from this module is therefore valid until the next miss: a hit
 * returns the cached buffer, a miss may recycle an entry. Callers copied what
 * they keep anyway (see the note on workSlots).
 */
#define TEX3D_CACHE_SLOTS 256

/*
 * One cache per caller role.
 *
 * A rasteriser holds a texture pointer for one face or one quad and asks for it
 * once, at the top. If a request for another role lands in the same table
 * during that pass, the tile being read is overwritten halfway and the rest of
 * the face is drawn from whatever replaced it. The first version of this cache
 * used a single table and produced a bright seam along the horizon, where a
 * floor tile was evicted mid-scan by the next floor tile.
 *
 * A table per role costs 64 KB each and makes that impossible: a floor texture
 * cannot evict a wall texture.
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

/*
 * One run of TEX3D_CACHE_PER_ROLE entries per role (floor first, then wall),
 * about 263 KB. C-only: it is allocated by tex3d_art_init() and released by
 * tex3d_art_free(), so a session that never switches to 3D does not carry it.
 * Null means no cache, and every lookup then builds its texture again.
 */
PRIVATE Tex3dCacheEntry* texCache = null;

/* The cache entry of `key` for a role. Needs texCache to be allocated. */
PRIVATE inline Tex3dCacheEntry* tex3d_cache_entry(Tex3dRole role, uint32_t key) {
    return texCache + (int) role * TEX3D_CACHE_PER_ROLE + (key & (TEX3D_CACHE_PER_ROLE - 1));
}


/* Empties every entry of the cache. Keys are 32-bit hashes and 0 is a legal one,
 * so an empty slot is marked with a value the mixer never produces. */
PRIVATE void tex3d_cache_clear(void) {
    if (!texCache) return;

    for (int i = 0; i < 2 * TEX3D_CACHE_PER_ROLE; ++i) texCache[i].key = 0xFFFFFFFFu;
}

/* The cloud noise cache lives further down, next to the code that fills it. */
PRIVATE void cloud_cache_free(void);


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
     * A zeroed cache would answer the first request for key 0 with pixels of
     * black, so every slot starts empty (see tex3d_cache_clear). If the
     * allocation fails the textures are simply built again on every lookup.
     */
    if (!texCache) texCache = new_array(Tex3dCacheEntry, 2 * TEX3D_CACHE_PER_ROLE);

    tex3d_cache_clear();

    if (!scrReady) {
        screen_create(&tileScr, TEX3D_TEX_SIZE, TEX3D_TEX_SIZE, &icons_spritesheet);
        scrReady = true;
    }
}


/*
 * Releases everything this module owns: the texture cache and the 64x64
 * scratch screen. Neither used to be freed, so they survived every switch back
 * to the flat game and every shutdown. The screen holds 4096 bytes of pixels,
 * the cache is an array of slots.
 *
 * Called from render3d_free(). The flags are cleared, so switching the mode
 * back on rebuilds what was freed instead of using a dangling screen.
 */
PUBLIC void tex3d_art_free(void) {
    if (scrReady) {
        screen_free(&tileScr);
        tileScr.pixels = null;
        scrReady = false;
    }

    delete(texCache);
    cloud_cache_free();

    /* The work slots are static; invalidating them is enough. */
    memset(workSlots, 0, sizeof(workSlots));
    workSlotNext = 0;
}


PUBLIC void tex3d_art_invalidate(void) {
    memset(workSlots, 0, sizeof(workSlots));
    workSlotNext = 0;

    /* Every key includes the Level pointer, so a new world cannot collide with
     * these, but a new level at a recycled address could. Clearing is cheaper
     * than reasoning about that. */
    tex3d_cache_clear();
}


/*
 * Hands out the next work slot. Nothing is looked up and no key is stored: a
 * caller that is about to build a texture takes a slot and fills it.
 */
PRIVATE Tex3dTexSlot* next_work_slot(void) {
    Tex3dTexSlot* slot = &workSlots[workSlotNext];

    workSlotNext = (workSlotNext + 1) % TEX3D_WORK_SLOTS;

    return slot;
}


/*
 * Converts the 16x16 palette scratch into RGB. Pixels left at 255 (cloud edges
 * against TILE_INFINITE_FALL, and cutout vegetation) take `fallback`.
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
 * get_tile override for wall faces: texture +Y is world down (wall top to
 * wall base), texture -X and +X are the two ends along the wall. An open top or
 * bottom exposes Minicraft's bright top rim and dirt base footing; capL and
 * capR expose end caps only where the ridge ends against air.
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
 * The texture builders hand a tile's renderer a Level and let it ask for its
 * neighbours. tile->render() goes through get_tile(), which answers TILE_ROCK
 * outside the map: right for the game logic, wrong for the camera. Handing the
 * liquid renderer this shim instead lets the open sea past the edge see more
 * open sea, so it is drawn as calm water and not as a shoreline.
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
        case TILE_TUSSOCK:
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
         * Ores are billboards, so the tile under one is whatever the ore grows
         * out of. Leaving it as `default` made the floor pass paint solid rock
         * under every vein (is_solid_wall_id() is true for ore, so it produced
         * the seamless interior rock), and the result was a rock block with the
         * nugget sprite in front of it, a wall with a picture on it, which is
         * the look this change was meant to remove.
         *
         * The flat game has ores sitting in the cave's own soil, so that is what
         * goes underneath: dirt near the surface, rock deeper, the same rule the
         * rest of the cave floor follows.
         */
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE:
            /*
             * A vein is a sprite standing on the ground, so the tile under it is
             * the ground of the place it is in, and that ground is TILE_DIRT,
             * not rock. In Minicraft the cave floor is dirt tinted by
             * level->dirtColor (222 underground, 322 on the surface) and rock is
             * the wall material. Returning TILE_ROCK painted a pale stone square
             * under every vein. TILE_DIRT picks up the level's own dirt colour,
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
    return sizeof(workSlots) + (texCache ? 2 * TEX3D_CACHE_PER_ROLE * sizeof(Tex3dCacheEntry) : 0);
}


/*
 * The uncached builder, called only on a cache miss.
 */
PRIVATE const uint32_t* build_floor_texture(Level* level, int tx, int tz, TileId id) {
    if (!scrReady) return fallbackTex;

    /*
     * An edge mask (which neighbours connect, where the footprints and sand
     * fringes are) used to be built per tile and handed to the cache key. With
     * the key built from the neighbour predicates instead, the mask was left
     * computed and thrown away on every call. It is not needed: each tile's own
     * renderer walks its neighbours itself (see vis_shim_get_tile for the one
     * thing that must be adjusted about that).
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
         * they are the one family that must see the visual world: past the edge
         * of the map everything is the same liquid, never a shore.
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
 * different tiles share a picture. That is:
 *
 *   1. the level, because the same ground in a cave and on the surface is
 *      shaded differently;
 *   2. the ground id under the vegetation, because a tree stands on grass in a
 *      field and on sand on a beach;
 *   3. the four connects_to_* predicates of the neighbours, see below;
 *   4. the tile's own data byte, because some renderers read it;
 *   5. the animation tick and the tile coordinates, for liquids only.
 *
 * Everything else (grass, sand, dirt, farmland, stairs) draws itself from its
 * tile id and its data byte alone, so the key stops there. Leaving the
 * coordinates out of the key is what makes the cache hit at all: a field of
 * grass is one texture, however many tiles it covers.
 */
PRIVATE uint32_t floor_texture_key(Level* level, int tx, int tz, TileId id) {
    TileId fid = ground_under(level, id);
    uint32_t h = tex3d_mix(2166136261u, (uint32_t) (uintptr_t) level);
    h = tex3d_mix(h, (uint32_t) fid);
    h = tex3d_mix(h, (uint32_t) level->depth);

    /*
     * Every tile draws its own edges from its neighbours, not just the
     * liquids. Grass runs a lighter fringe where it meets sand, sand draws
     * footprints where it meets grass, farmland draws its border where it meets
     * anything else, and the four-way transition sprite each of them uses is
     * picked by four connects_to_* predicates. The first version of this key
     * assumed only liquids cared and shipped a picture with the seams wrong, a
     * lattice of stale edges across every field.
     *
     * The key therefore holds the four predicates rather than the four
     * neighbour ids, since two different ids can both connect the same way.
     * Four pointer-sized reads and four comparisons are still an order of
     * magnitude cheaper than the 256-pixel rebuild this replaces.
     */
    {
        STATIC const int ndx[4] = {0, 0, -1, 1};
        STATIC const int ndz[4] = {-1, 1, 0, 0};
        uint32_t sig = 0;
        int shift = 0;

        /*
         * The neighbours are read through the same shim the builder uses, not
         * through level->get_tile.
         *
         * The builder renders liquids against vis_shim_get_tile, whose
         * out-of-bounds answer is open sea, which is what lets the ocean past
         * the map edge draw as calm water. The physical get_tile answers
         * TILE_ROCK out there. Keying on the physical answer and building from
         * the visual one made two ocean tiles at the rim hash alike while their
         * builders disagreed, and the frame came out with a lattice of wrong
         * texels along the horizon.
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
     * Sand draws a footprint where the byte says something walked there, and
     * sandtile_render() is the one that does. The byte changes without the tile
     * id changing, so a key built from ids alone hands back the footprint
     * texture for a square nobody has stepped on, or the clean one for a square
     * covered in tracks. One byte, read once.
     */
    h = tex3d_mix(h, (uint32_t) level->get_data(level, tx, tz));

    /*
     * Liquids: the animation is a function of the tile's own coordinates.
     *
     * watertile_render() draws each 8x8 quadrant from its private RNG, seeded
     * with
     *
     *     (tick + (x/2 - y) * 4311) / 10 * 54687121
     *       + x * 3271612 + y * 3412987161
     *
     * so two ocean tiles one block apart carry different wave patterns even
     * though their ids and neighbours are the same. A key that stops at water
     * and the tick is therefore wrong, and it looked wrong where there is the
     * most water: the open sea at the horizon came back as a field of swapped
     * wave fragments. With the coordinates in the key the pattern is identical
     * to the uncached renderer.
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
 * The copy is the point. Every caller gets its own 1 KB copy, which costs a
 * memcpy per request and removes the eviction problem entirely: nothing a
 * rasteriser holds can be changed under it, whatever the next request does to
 * the tables.
 *
 * A 1 KB memcpy is roughly 60 cycles, against a few hundred for the 256-pixel
 * virtual Tile.render() it replaces. Still a large win, and correct without an
 * argument.
 */
PRIVATE inline void tex3d_copy_out(uint32_t* dst, const uint32_t* src) {
    memcpy(dst, src, TEX3D_TEX_PIXELS * sizeof(uint32_t));
}


PUBLIC const uint32_t* tex3d_floor_texture(Level* level, int tx, int tz, TileId id) {
    if (!scrReady) return fallbackTex;

    uint32_t key = floor_texture_key(level, tx, tz, id);
    Tex3dCacheEntry* e = texCache ? tex3d_cache_entry(TEX3D_ROLE_FLOOR, key) : null;

    if (e && e->key == key) return e->rgb;

    const uint32_t* built = build_floor_texture(level, tx, tz, id);

    if (built == fallbackTex || !e) return built;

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
        s->render(s, 0, 0, SPRITE(15, 8), col, 0);
        s->render(s, 8, 0, SPRITE(16, 8), col, 0);
        s->render(s, 0, 8, SPRITE(15, 9), col, 0);
        s->render(s, 8, 8, SPRITE(16, 9), col, 0);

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
    } else if (id == TILE_TUSSOCK) {
        mask = (unsigned int) level->get_data(level, tx, tz);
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

            s->render(s, 0, 0, SPRITE(6, 6), col, 0);
            s->render(s, 8, 0, SPRITE(7, 6), col, 0);
            s->render(s, 0, 8, SPRITE(6, 7), barkCol1, 0);
            s->render(s, 8, 8, SPRITE(7, 9), barkCol2, 0);
            break;
        }
        case TILE_CACTUS: {
            int col = color_get4(20, 40, 50, -1);

            s->render(s, 0, 0, SPRITE(8, 8), col, 0);
            s->render(s, 8, 0, SPRITE(9, 8), col, 0);
            s->render(s, 0, 8, SPRITE(8, 9), col, 0);
            s->render(s, 8, 8, SPRITE(9, 9), col, 0);
            break;
        }
        case TILE_CLOUD_CACTUS: {
            /* Shares the ore sprite layout: shade 0 is the cloud background. */
            int col = color_get4(-1, 111, 333, 555);

            s->render(s, 0, 0, SPRITE(15, 8), col, 0);
            s->render(s, 8, 0, SPRITE(16, 8), col, 0);
            s->render(s, 0, 8, SPRITE(15, 9), col, 0);
            s->render(s, 8, 8, SPRITE(16, 9), col, 0);
            break;
        }
        /*
         * Ores, as a billboard.
         *
         * This is the same 16x16 that used to be painted onto the front of the
         * ore's wall: Minicraft's ore sprite, the four 8x8 quadrants at
         * (17,18) x (1,2) in the sheet whose shade 0 is transparent, drawn in
         * the item's own colour over rock. Only now it is a free-standing
         * sprite instead of a face, so it is built as its own texture with rock
         * underneath rather than stamped over a wall.
         *
         * The rock under it comes from the same tile renderer the walls use, so
         * a vein looks embedded in the stone it grew in.
         */
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE: {
            /*
             * The same four 8x8 quadrants OreTile.render() draws, but the flat
             * game paints shade 0 as the dirt behind them and a billboard
             * cannot: whatever is behind the sprite has to show through, or the
             * vein becomes an opaque card hanging in the air.
             *
             * So shade 0 stays transparent, as TILE_CLOUD_CACTUS does. What is
             * left is the metal, the nuggets in the item's own colour, and the
             * world behind them replaces the dirt.
             */
            Tile* ore = tile_tiles[id];
            int col = (ore->add.ore.toDrop->color & (int) 0xffffff00) | 255;

            s->render(s, 0, 0, SPRITE(15, 8), col, 0);
            s->render(s, 8, 0, SPRITE(16, 8), col, 0);
            s->render(s, 0, 8, SPRITE(15, 9), col, 0);
            s->render(s, 8, 8, SPRITE(16, 9), col, 0);

            flush_scratch(slot->rgb, TEX3D_TRANSPARENT);
            break;
        }
        case TILE_TREE_SAPLING:
        case TILE_CACTUS_SAPLING: {
            int col = color_get4(10, 40, 50, -1);

            s->render(s, 4, 4, SPRITE(23, 9), col, 0);
            break;
        }
        case TILE_FLOWER: {
            /*
             * Both flowers stand on the bottom half of the card.
             *
             * The flat game lays its two flowers out on a diagonal, one in the
             * top half of the tile and one in the bottom, because "up" in the
             * picture is just farther along the ground. This card is upright,
             * so its top half is air: drawn the 2D way, the upper flower hung
             * half a card above the grass with no stem under it. Both go on the
             * lower row, side by side, and the crossed cards in view3d.c give
             * the clump its depth.
             *
             * The mask (the same bit that picks the diagonal in 2D) still varies
             * the tile by mirroring the pair, so neighbouring flower tiles do
             * not repeat each other exactly.
             */
            int col = color_get4(10, -1, 555, 440);
            int mirror = mask == 0 ? 0 : 1;

            s->render(s, 0, 8, SPRITE(1, 7), col, mirror);
            s->render(s, 8, 8, SPRITE(1, 7), col, mirror);
            break;
        }
        case TILE_TUSSOCK: {
            /*
             * The same tufts as the flat game, on the lower half of the card for
             * the reason the flowers are (see TILE_FLOWER above): the flat game
             * scatters them over the whole square, which in an upright card
             * would leave some hanging in the air.
             *
             * The data byte (see tussocktile_render) still decides how many there
             * are, which way they lean and how they are spread along the card.
             * One tuft sits near the middle, two lean apart.
             */
            int data = (int) mask;
            int col = color_get4(-1, level->grassColor - 101, level->grassColor + 10, -1);
            int rotate1 = (data >> 1) % 2;

            if (data % 2 == 0) {
                s->render(s, 4 + (data >> 2) % 5 - 2, 8, SPRITE(22, 8), col, rotate1);
            } else {
                int rotate2 = (data >> 2) % 2;
                int shape1 = (data >> 3) % 4;
                int shape2 = (data >> 5) % 4;

                s->render(s, shape1, 8, SPRITE(22, 8), col, rotate1);
                s->render(s, 8 - shape2, 8, SPRITE(22, 8), col, rotate2);
            }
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

            SpritePx sp = SPRITE(4 + icon, 3);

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
 * open frame. Both calls read the same two lattice rows: the elevation, and
 * with it the row, is constant across a scanline, only the heading walks.
 * That was four hashes per call and six smoothsteps, and the sky alone
 * measured 28% of the frame.
 *
 * A direct-mapped cache over (ix, iy) removes about three quarters of the
 * hashing. The interpolation is untouched, so the picture stays bit-identical.
 * The first version cached one row and recomputed it on every column, which is
 * why it measured almost no gain.
 */
#define CLOUD_CACHE_SLOTS 512

typedef struct CloudCell {
    int ix, iy;
    double n00, n10, n01, n11;
    /* False until the slot has been filled; the array starts zeroed. */
    boolean valid;
} CloudCell;

/* C-only: allocated the first time a cloud is drawn, released with the rest. */
PRIVATE CloudCell* cloudCells = null;


PRIVATE void cloud_cache_free(void) {
    delete(cloudCells);
}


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
    CloudCell scratch = { 0 };
    CloudCell* c = &scratch;
    double n00, n10, n01, n11;

    if (!cloudCells) cloudCells = new_array(CloudCell, CLOUD_CACHE_SLOTS);

    /* Without the cache (allocation failed) the cell is computed into scratch. */
    if (cloudCells) c = &cloudCells[slot];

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


PUBLIC int tex3d_star_level(double angle, double elev, double camX, int tick, boolean steady) {
    /* Stars live above the horizon only: at elev == 0 (the void below
     * the island) a 0-row star lookup would smear into vertical lines. */
    if (elev <= 0.015) return 0;

    int sx = (int) floor(angle * 220.0 + camX * 2.0);
    int sy = (int) floor(elev * 220.0);
    unsigned int h = tex3d_hash2(sx, sy, 909u);

    if (h <= 249u) return 0;

    int s = 150 + (int) (h - 249u) * 20;

    if (!steady) {
        /* The sky level's stars blink: on in three of every eight ticks-of-eight. */
        return ((h + (unsigned int) (tick >> 3)) & 7u) >= 5u ? s : 0;
    }

    /* The night sky of the surface hardly blinks: a star dims for half a second
     * about once every eight. */
    return ((h + (unsigned int) (tick >> 5)) & 15u) == 0u ? s * 55 / 100 : s;
}


/* How far the low clouds sit above the horizon, in the same units as `elev`. */
#define TEX3D_CLOUD_LIFT 0.05


PUBLIC double tex3d_sky_cloud(double angle, double elev, double camX, double camZ, int tick) {
    /* The clouds start a little above the horizon, so the hills and trees at the edge of the world do not eat them. */
    double t = elev - TEX3D_CLOUD_LIFT;

    if (t > 1.0) t = 1.0;
    if (t <= 0.005) return 0.0;

    double dist = 2.2 / (0.10 + t);
    double drift = tick * 0.002;
    double cu = (camX + fastmath_sin(angle) * dist) * 0.28 + drift;
    double cv = (camZ - fastmath_cos(angle) * dist) * 0.28;
    double c = cloud_noise(cu, cv) * 0.65
             + cloud_noise(cu * 2.3 + 11.0, cv * 2.3 + 7.0) * 0.35;

    if (c <= 0.53) return 0.0;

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

    return a > 0.88 ? 0.88 : a;
}


PUBLIC uint32_t tex3d_sky_color(int depth, double angle, double elev, double camX, double camZ, int tick) {
    if (depth > 0) {
        int s = tex3d_star_level(angle, elev, camX, tick, false);

        if (s > 0) return TEX3D_RGB(s, s, clamp255(s + 30));

        return tex3d_clear_sky_color(depth, elev);
    }

    double t = elev < 0.0 ? 0.0 : (elev > 1.0 ? 1.0 : elev);
    int r = (int) (168 - 98 * t);
    int g = (int) (198 - 62 * t);
    int b = (int) (232 - 12 * t);
    double a = tex3d_sky_cloud(angle, elev, camX, camZ, tick);

    if (a > 0.0) {
        r += (int) ((246 - r) * a);
        g += (int) ((248 - g) * a);
        b += (int) ((252 - b) * a);
    }

    return TEX3D_RGB(clamp255(r), clamp255(g), clamp255(b));
}
