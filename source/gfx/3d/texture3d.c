/*
 * tex3d_art.c - Minicraft-native tile texture cache and procedural sky.
 *
 * C-only: walls, floors, banks and vegetation are rasterised through a
 * 16x16 Screen using Minicraft's own Tile.render() methods, so every
 * transition border, neighbour connector, sand footprint and water/lava
 * animation frame matches the 2D game pixel for pixel.
 */
#include "texture3d.h"

#include <math.h>
#include <string.h>

#include "../color.h"
#include "../screen.h"
#include "../../extern/icons_data.h"
#include "../../item/resource/resource.h"
#include "../../level/tile/tile.h"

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
unsigned char tex3d_crack_tex[3][TEX3D_TEX_PIXELS];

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

                tex3d_crack_tex[stage][x + y * TEX3D_TEX_SIZE] = (unsigned char) (110 + stage * 40);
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
 * cloud edges against INFINITE_FALL, or cutout vegetation) take `fallback`.
 */
PRIVATE void flush_scratch(uint32_t* out, uint32_t fallback) {
    for (int i = 0; i < TEX3D_TEX_PIXELS; ++i) {
        unsigned char p = tileScr.pixels[i];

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


PRIVATE boolean is_solid_wall_id(TileID id) {
    return id == ROCK || id == HARD_ROCK
        || id == IRON_ORE || id == GOLD_ORE || id == GEM_ORE;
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
    if (dy < 0) return wallCtx.openTop ? tiles[DIRT] : wallCtx.mat;
    if (dy > 0) return wallCtx.openBottom ? tiles[DIRT] : wallCtx.mat;
    if (dx < 0) return wallCtx.capL ? tiles[DIRT] : wallCtx.mat;
    return wallCtx.capR ? tiles[DIRT] : wallCtx.mat;
}


/*
 * A Level whose tiles are read through the visual lookup.
 *
 * The texture builders hand the tile's own renderer a Level and let it ask
 * for its neighbours. tile->render() goes through get_tile(), and that one
 * answers ROCK outside the map - which is what the game logic wants, but not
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
PRIVATE TileID ground_under(Level* level, TileID id) {
    switch (id) {
        case TREE:
        case FLOWER:
        case TREE_SAPLING:
            return GRASS;
        case CACTUS:
        case CACTUS_SAPLING:
            return SAND;
        case CLOUD_CACTUS:
            return CLOUD;
        case WHEAT:
            return FARMLAND;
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
        case IRON_ORE:
        case GOLD_ORE:
        case GEM_ORE:
            /*
             * A vein is a sprite standing on the ground, so the tile under it
             * is the ground of the place it is in - and that ground is DIRT,
             * not rock. In Minicraft the cave floor is dirt tinted by
             * level->dirtColor (222 underground, 322 on the surface); rock is
             * the wall material. Returning ROCK here painted a pale stone
             * square under every vein, which is exactly the mismatched patch
             * this has to avoid. DIRT picks up the level's own dirt colour,
             * so the patch disappears.
             */
            (void) level;
            return DIRT;
        default:
            (void) level;
            return id;
    }
}


PUBLIC size_t tex3d_work_bytes(void) {
    return sizeof(workSlots);
}


PUBLIC const uint32_t* tex3d_floor_texture(Level* level, int tx, int tz, TileID id) {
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
    TileID fid = ground_under(level, id);

    Tex3dTexSlot* slot = next_work_slot();

    if (is_solid_wall_id(fid)) {
        /* Floor hidden inside/under a solid block: seamless interior rock. */
        Level shim = *level;
        TileID base = fid == HARD_ROCK ? HARD_ROCK : ROCK;

        wallCtx.cx = tx;
        wallCtx.cz = tz;
        wallCtx.mat = tiles[base];
        wallCtx.capL = wallCtx.capR = false;
        wallCtx.openTop = wallCtx.openBottom = false;
        shim.get_tile = wall_shim_get_tile;
        render_tile_scratch(wallCtx.mat, &shim, tx, tz);
    } else if (fid == WATER || fid == LAVA) {
        /*
         * Liquids look at their neighbours to decide where the froth is, so
         * they are the one family that must see the visual world: past the
         * edge of the map everything is the same liquid, never a shore.
         */
        visLevel = *level;
        visLevel.get_tile = vis_shim_get_tile;
        visSrc = level;
        render_tile_scratch(tiles[fid], &visLevel, tx, tz);
    } else {
        render_tile_scratch(tiles[fid], level, tx, tz);
    }

    /* Sky-void blue shows through cloud edges against INFINITE_FALL. */
    flush_scratch(slot->rgb, TEX3D_RGB(16, 22, 44));
    return slot->rgb;
}


PUBLIC const uint32_t* tex3d_wall_texture(Level* level, int tx, int tz, TileID id, int openDir) {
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

    TileID base = id == HARD_ROCK ? HARD_ROCK : ROCK;
    Level shim = *level;
    uint32_t edgeRgb[TEX3D_TEX_PIXELS];

    shim.get_tile = wall_shim_get_tile;
    wallCtx.cx = tx;
    wallCtx.cz = tz;
    wallCtx.mat = tiles[base];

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
    if (id == IRON_ORE || id == GOLD_ORE || id == GEM_ORE) {
        Tile* ore = tiles[id];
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
            unsigned char p = s->pixels[i];

            if (p != 255) slot->rgb[i] = tex3d_pal_rgb[p];
        }
    }

    return slot->rgb;
}


PUBLIC const uint32_t* tex3d_interior_texture(Level* level, TileID id) {
    if (!scrReady) return fallbackTex;

    if (id != SAND && id != ROCK && id != HARD_ROCK && id != CLOUD) id = DIRT;

    Tex3dTexSlot* slot = next_work_slot();

    wallCtx.cx = 0;
    wallCtx.cz = 0;
    wallCtx.mat = tiles[id];
    wallCtx.capL = wallCtx.capR = false;
    wallCtx.openTop = wallCtx.openBottom = false;

    Level shim = *level;

    shim.get_tile = wall_shim_get_tile;
    render_tile_scratch(wallCtx.mat, &shim, 0, 0);
    flush_scratch(slot->rgb, TEX3D_RGB(0, 0, 0));
    return slot->rgb;
}


PUBLIC const uint32_t* tex3d_vegetation_texture(Level* level, int tx, int tz, TileID id) {
    if (!scrReady) return fallbackTex;

    unsigned int mask = 0;

    if (id == TREE) {
        static const int dx[8] = {0, 0, -1, 1, -1, 1, -1, 1};
        static const int dz[8] = {-1, 1, 0, 0, -1, -1, 1, 1};

        for (int i = 0; i < 8; ++i) {
            if (tex3d_tile_id(level, tx + dx[i], tz + dz[i]) == TREE) mask |= 1u << i;
        }
    } else if (id == FLOWER) {
        mask = (unsigned int) ((level->get_data(level, tx, tz) / 16) % 2);
    } else if (id == WHEAT) {
        int icon = level->get_data(level, tx, tz) / 10;
        mask = (unsigned int) (icon > 5 ? 5 : icon);
    }

    Tex3dTexSlot* slot = next_work_slot();

    memset(tileScr.pixels, 255, TEX3D_TEX_PIXELS);
    tileScr.xOffset = 0;
    tileScr.yOffset = 0;

    Screen* s = &tileScr;

    switch (id) {
        case TREE: {
            /* Exact treetile_render() sprites & colours, grass shade transparent. */
            boolean u  = (mask & 1u) != 0;
            boolean d  = (mask & 2u) != 0;
            boolean l  = (mask & 4u) != 0;
            boolean r  = (mask & 8u) != 0;
            boolean ul = (mask & 16u) != 0;
            boolean ur = (mask & 32u) != 0;
            boolean dl = (mask & 64u) != 0;
            boolean dr = (mask & 128u) != 0;

            int col = get_color4(10, 30, 151, -1);
            int barkCol1 = get_color4(10, 30, 430, -1);
            int barkCol2 = get_color4(10, 30, 320, -1);

            s->render(s, 0, 0, (u && ul && l) ? 10 + 1 * 32 : 9 + 0 * 32, col, 0);
            s->render(s, 8, 0, (u && ur && r) ? 10 + 2 * 32 : 10 + 0 * 32, (u && ur && r) ? barkCol2 : col, 0);
            s->render(s, 0, 8, (d && dl && l) ? 10 + 2 * 32 : 9 + 1 * 32, (d && dl && l) ? barkCol2 : barkCol1, 0);
            s->render(s, 8, 8, (d && dr && r) ? 10 + 1 * 32 : 10 + 3 * 32, (d && dr && r) ? col : barkCol2, 0);
            break;
        }
        case CACTUS: {
            int col = get_color4(20, 40, 50, -1);

            s->render(s, 0, 0, 8 + 2 * 32, col, 0);
            s->render(s, 8, 0, 9 + 2 * 32, col, 0);
            s->render(s, 0, 8, 8 + 3 * 32, col, 0);
            s->render(s, 8, 8, 9 + 3 * 32, col, 0);
            break;
        }
        case CLOUD_CACTUS: {
            /* Shares the ore sprite layout: shade 0 is the cloud background. */
            int col = get_color4(-1, 111, 333, 555);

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
        case IRON_ORE:
        case GOLD_ORE:
        case GEM_ORE: {
            /*
             * The same four 8x8 quadrants Minicraft's OreTile.render() draws,
             * but the flat game paints shade 0 as the dirt behind them and a
             * billboard cannot: whatever is behind the sprite has to show
             * through, or the vein becomes an opaque card hanging in the air.
             *
             * So shade 0 is left transparent, exactly as CLOUD_CACTUS does.
             * What is left is the metal: the nuggets, in the item's own
             * colour, floating in the world. Everything that used to be dirt
             * around them is now the world behind them.
             */
            Tile* ore = tiles[id];
            int col = (ore->add.ore.toDrop->color & (int) 0xffffff00) | 255;

            s->render(s, 0, 0, 17 + 1 * 32, col, 0);
            s->render(s, 8, 0, 18 + 1 * 32, col, 0);
            s->render(s, 0, 8, 17 + 2 * 32, col, 0);
            s->render(s, 8, 8, 18 + 2 * 32, col, 0);

            flush_scratch(slot->rgb, TEX3D_TRANSPARENT);
            break;
        }
        case TREE_SAPLING:
        case CACTUS_SAPLING: {
            int col = get_color4(10, 40, 50, -1);

            s->render(s, 4, 4, 11 + 3 * 32, col, 0);
            break;
        }
        case FLOWER: {
            int col = get_color4(10, -1, 555, 440);
            int ox = mask == 0 ? 0 : 8;

            s->render(s, ox, 0, 1 + 1 * 32, col, 0);
            s->render(s, 8 - ox, 8, 1 + 1 * 32, col, 0);
            break;
        }
        case WHEAT: {
            int dirt = level->dirtColor;
            int col = get_color4(-1, -1, dirt, 50);
            int icon = (int) mask;

            if (icon >= 3) {
                col = get_color4(-1, -1, 50 + icon * 100, 40 + (icon - 3) * 2 * 100);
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


PRIVATE double cloud_noise(double x, double y) {
    int ix = (int) floor(x);
    int iy = (int) floor(y);
    double fx = x - ix;
    double fy = y - iy;
    double sx = fx * fx * (3.0 - 2.0 * fx);
    double sy = fy * fy * (3.0 - 2.0 * fy);

    double n00 = tex3d_hash2(ix, iy, 777u) / 255.0;
    double n10 = tex3d_hash2(ix + 1, iy, 777u) / 255.0;
    double n01 = tex3d_hash2(ix, iy + 1, 777u) / 255.0;
    double n11 = tex3d_hash2(ix + 1, iy + 1, 777u) / 255.0;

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
    double cu = (camX + sin(angle) * dist) * 0.28 + drift;
    double cv = (camZ - cos(angle) * dist) * 0.28;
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
