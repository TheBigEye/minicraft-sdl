/*
 * world3d.c - Stepped mountain terraces and volumetric cloud profiles.
 */
#include "world3d.h"

#include <math.h>
#include <string.h>

#include "../color.h"
#include "texture3d.h"
#include "../../utils/fastmath.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TERR_RGB(r, g, b) ((uint32_t) (((r) << 16) | ((g) << 8) | (b)))

/* Surface TILE_STAIRS_UP positions (linked 1:1 with sky TILE_STAIRS_DOWN), rescanned
 * at most once per level per frame. */
#define MAX_SKY_STAIRS 16
PRIVATE const Level* stairScanLevel = null;
PRIVATE int numSkyStairs = 0;
PRIVATE int skyStairX[MAX_SKY_STAIRS];
PRIVATE int skyStairZ[MAX_SKY_STAIRS];


PUBLIC void world3d_forget_level(void) {
    /* Called on level change and on world reset. The only per-level state
     * worth dropping is the surface stair list: heights are recomputed from
     * the tiles every time, so there is nothing else to invalidate. */
    stairScanLevel = null;
    numSkyStairs = 0;
}


/*
 * What counts as a stone column - a block you can stand on and that fills the
 * space above the floor with rock.
 *
 * Ores are NOT here, and that is the whole point of this distinction. A vein
 * is drawn as a billboard: a flat sprite of nuggets hanging in the world. If
 * it also counted as a stone column, the terrain system would give it a
 * height, the rock around it would treat it as filled (so it would pour no
 * faces against it), and the result would be a sprite sitting inside a hole
 * in the rock - a stone pocket with ore painted on the back wall. That is
 * exactly what the ore billboard was supposed to stop looking like.
 *
 * With ores out of the column system, the rock around a vein behaves as if
 * the vein were open space: it draws a face on that side, and the game's own
 * cave wall is what you see behind the sprite. The sprite stands in front of
 * it, and the vein reads as a lump of ore on the wall - a decoration, not a
 * block.
 *
 * This is safe for gameplay because nothing here decides what the player can
 * walk into: collision is tile_may_pass(), and oretile_may_pass() still
 * returns false, so a vein is as solid to walk into as it ever was. This is
 * only about how the world is drawn.
 */
PRIVATE boolean solid_rock(TileId id) {
    return id == TILE_ROCK || id == TILE_HARD_ROCK;
}


/* Smooth 2D value noise in [0, 1], C1-continuous via smoothstep. */
PRIVATE double vnoise(double x, double z, unsigned int seed) {
    int ix = (int) floor(x);
    int iz = (int) floor(z);
    double fx = x - ix;
    double fz = z - iz;
    double sx = fx * fx * (3.0 - 2.0 * fx);
    double sz = fz * fz * (3.0 - 2.0 * fz);

    double n00 = tex3d_hash2(ix, iz, seed) / 255.0;
    double n10 = tex3d_hash2(ix + 1, iz, seed) / 255.0;
    double n01 = tex3d_hash2(ix, iz + 1, seed) / 255.0;
    double n11 = tex3d_hash2(ix + 1, iz + 1, seed) / 255.0;

    double a = n00 + (n10 - n00) * sx;
    double b = n01 + (n11 - n01) * sz;

    return a + (b - a) * sz;
}


/*
 * How tall the rock columns are at this tile, i.e. where the cave roof sits.
 *
 * Most of the cave is full height, but a slow noise field dips it by up to
 * WORLD3D_CAVE_LOW_DIP over stretches of ~10 blocks. Because the dip is a
 * smooth function of world position rather than a per-tile random value,
 * two neighbouring tiles agree at their shared edge and the wall faces meet
 * the roof without a step.
 *
 * `open` shapes the dip: it only applies where the tile is not packed
 * against rock on both axes, so a 1-wide tunnel keeps a flat low roof
 * instead of rippling, while a chamber's roof undulates.
 */
PUBLIC float world3d_cave_wall_height(const Level* level, int tx, int tz) {
    (void) level;

    /* Sample in continuous space at the tile centre so the value is the same
     * whether this is called for a tile or for its neighbour's shared edge. */
    double n = vnoise(tx * 0.11, tz * 0.11, 0x1C0DEu);

    /* Bias so most of the map keeps the full height and the dips are the
     * exception: only the lower part of the noise range subtracts. */
    double dip = n < 0.45 ? 0.0 : (n - 0.45) / 0.55;

    dip = dip * dip * (3.0 - 2.0 * dip);   /* smoothstep, no creases */

    return (float) (WORLD3D_CAVE_WALL_H - WORLD3D_CAVE_LOW_DIP * dip);
}


PUBLIC float world3d_mountain_height(const Level* level, int tx, int tz) {
    /* Outside the map there is no terrain: the surface is all open sea, the
     * sky is empty air. Returning 2.0f here used to raise a rock wall around
     * the whole world. */
    if (tx < 0 || tz < 0 || tx >= level->w || tz >= level->h) return 0.0f;

    TileId id = (TileId) level->tiles[tx + tz * level->w];

    if (!solid_rock(id)) return 0.0f;

    /* Cave walls rise to this tile's roof plane. The ceiling mesh is sewn
     * onto exactly the same value, so low regions get low walls and the two
     * never part company. */
    if (level->depth < 0) return world3d_cave_wall_height(level, tx, tz);

    /* Euclidean distance to the nearest open tile (up to 5 blocks away). */
    double bestD2 = 36.0;

    for (int dz = -5; dz <= 5; ++dz) {
        for (int dx = -5; dx <= 5; ++dx) {
            double d2 = (double) (dx * dx + dz * dz);

            if (d2 >= bestD2) continue;

            if (!solid_rock(tex3d_tile_id(level, tx + dx, tz + dz))) {
                bestD2 = d2;
            }
        }
    }

    double eDist = sqrt(bestD2);
    unsigned int seed = 0x51A7u + (unsigned int) level->depth * 977u;
    double n = vnoise(tx * 0.28, tz * 0.28, seed) * 0.65
             + vnoise(tx * 0.61 + 7.0, tz * 0.61 + 3.0, seed ^ 0xBEEFu) * 0.35;
    double score = eDist + (n - 0.5) * 0.85;
    float height;

    if (score < 1.55)      height = WORLD3D_TIER_1;
    else if (score < 2.55) height = WORLD3D_TIER_2;
    else if (score < 3.55) height = WORLD3D_TIER_3;
    else if (score < 4.55) height = WORLD3D_TIER_4;
    else                   height = WORLD3D_TIER_5;

    /* Keep the hard-rock ring around surface stairs to the sky as a low
     * half-block podium so the up-stairs remain visible from the approach. */
    if (level->depth == 0) {
        if (stairScanLevel != level) {
            stairScanLevel = level;
            numSkyStairs = 0;

            for (int sz = 0; sz < level->h && numSkyStairs < MAX_SKY_STAIRS; ++sz) {
                for (int sx = 0; sx < level->w && numSkyStairs < MAX_SKY_STAIRS; ++sx) {
                    if (level->tiles[sx + sz * level->w] == TILE_STAIRS_UP) {
                        skyStairX[numSkyStairs] = sx;
                        skyStairZ[numSkyStairs] = sz;
                        ++numSkyStairs;
                    }
                }
            }
        }

        for (int i = 0; i < numSkyStairs; ++i) {
            double dx = (double) (tx - skyStairX[i]);
            double dz = (double) (tz - skyStairZ[i]);
            double d2 = dx * dx + dz * dz;

            if (d2 <= 2.6 * 2.6) {
                height = WORLD3D_STAIR_RING_H;
                break;
            }
            if (d2 <= 3.6 * 3.6 && height > WORLD3D_TIER_1) height = WORLD3D_TIER_1;
        }
    }

    return height;
}


PUBLIC boolean world3d_is_cloud_mass(const Level* level, int tx, int tz) {
    if (tx < 0 || tz < 0 || tx >= level->w || tz >= level->h) return false;

    TileId id = (TileId) level->tiles[tx + tz * level->w];

    return id == TILE_CLOUD || id == TILE_CLOUD_CACTUS;
}


PRIVATE boolean flat_sky_tile(const Level* level, int tx, int tz) {
    if (tx < 0 || tz < 0 || tx >= level->w || tz >= level->h) return false;
    return level->tiles[tx + tz * level->w] == TILE_STAIRS_DOWN;
}


/*
 * Height at an integer grid corner (vx, vz): interior cloud corners puff up,
 * rim corners dip slightly, void corners tuck down into the billow skirt.
 */
PRIVATE double cloud_corner_height_uncached(const Level* level, int vx, int vz) {
    int mass = 0;
    int flat = 0;

    if (world3d_is_cloud_mass(level, vx - 1, vz - 1)) ++mass;
    if (world3d_is_cloud_mass(level, vx,     vz - 1)) ++mass;
    if (world3d_is_cloud_mass(level, vx - 1, vz))     ++mass;
    if (world3d_is_cloud_mass(level, vx,     vz))     ++mass;

    if (flat_sky_tile(level, vx - 1, vz - 1)) ++flat;
    if (flat_sky_tile(level, vx,     vz - 1)) ++flat;
    if (flat_sky_tile(level, vx - 1, vz))     ++flat;
    if (flat_sky_tile(level, vx,     vz))     ++flat;

    if (flat > 0) return 0.0;

    double n = vnoise(vx * 0.5, vz * 0.5, 0xC10Du);

    switch (mass) {
        case 4:  return 0.14 + 0.08 * n;
        case 3:  return 0.08 + 0.05 * n;
        case 2:  return 0.02 + 0.03 * n;
        case 1:  return -0.04;
        default: return -0.10;
    }
}


PRIVATE double cloud_corner_height(const Level* level, int vx, int vz) {
    return cloud_corner_height_uncached(level, vx, vz);
}


PUBLIC double world3d_cloud_height(const Level* level, double wx, double wz) {
    int tx = (int) floor(wx);
    int tz = (int) floor(wz);
    double u = wx - tx;
    double v = wz - tz;

    double h00 = cloud_corner_height(level, tx,     tz);
    double h10 = cloud_corner_height(level, tx + 1, tz);
    double h01 = cloud_corner_height(level, tx,     tz + 1);
    double h11 = cloud_corner_height(level, tx + 1, tz + 1);

    double top = h00 + (h10 - h00) * u;
    double bot = h01 + (h11 - h01) * u;
    double base = top + (bot - top) * v;

    /* Pillow billow vanishes on all four tile edges (sin(0) = sin(pi) = 0),
     * preserving exact C0 continuity with neighbouring tiles. A secondary
     * sin(2*pi) term adds smaller cotton puffs on top of each dome while
     * still vanishing at u,v in {0, 1}. */
    double pillow = fastmath_sin(M_PI * u) * fastmath_sin(M_PI * v);
    double subPuff = fastmath_sin(2.0 * M_PI * u) * fastmath_sin(2.0 * M_PI * v);
    double n = vnoise(wx * 1.35, wz * 1.35, 0xF17Fu);

    return base + pillow * (0.08 + 0.13 * n + 0.045 * subPuff);
}


PUBLIC void world3d_cloud_normal(const Level* level, double wx, double wz,
                               double* nx, double* ny, double* nz) {
    const double e = 0.03;
    double dhdx = (world3d_cloud_height(level, wx + e, wz)
                 - world3d_cloud_height(level, wx - e, wz)) / (2.0 * e);
    double dhdz = (world3d_cloud_height(level, wx, wz + e)
                 - world3d_cloud_height(level, wx, wz - e)) / (2.0 * e);
    double len = sqrt(dhdx * dhdx + 1.0 + dhdz * dhdz);

    *nx = -dhdx / len;
    *ny = 1.0 / len;
    *nz = -dhdz / len;
}


PUBLIC void world3d_cloud_billow(int vx0, int vz0, int vx1, int vz1, double along,
                               double* outTop, double* outMid, double* outBot) {
    /* Four cotton lobes per 1-block edge. Lobe amplitude is 0 at both edge
     * endpoints and lobe size is interpolated from vertex hashes, so every
     * skirt meeting at a grid corner evaluates the exact same profile. */
    double lobe = 0.5 - 0.5 * fastmath_cos(2.0 * M_PI * along * 4.0);
    double sizeA = 0.75 + 0.25 * (tex3d_hash2(vx0, vz0, 0xB112u) / 255.0);
    double sizeB = 0.75 + 0.25 * (tex3d_hash2(vx1, vz1, 0xB112u) / 255.0);
    double size = sizeA + (sizeB - sizeA) * along;
    double bulge = (0.07 + 0.17 * lobe) * size;

    *outTop = bulge * 0.55;
    *outMid = bulge;
    *outBot = bulge * 0.35 - 0.03;
}


/* --- irregular vaulted cave ceilings (underground) --------------------- */


PRIVATE double cave_corner_height_uncached(const Level* level, int vx, int vz) {
    /* Every corner sits on the cave's roof plane, which is the top of the
     * rock columns that form the walls. Keep this in step with
     * world3d_cave_wall_height(): the ceiling mesh sews flush to the walls at
     * exactly that y, so if the two disagree a gap or a lip appears where the
     * ceiling meets stone. */
    /*
     * A corner touching rock takes that rock's own height, evaluated once at
     * the shared edge. world3d_cave_wall_height() is continuous in world
     * space, so every corner on a given grid line agrees on the value and
     * the roof meets the wall tops exactly - which is what keeps a dip in
     * the roof from opening a slit above a dip in the walls.
     */
    int r00 = solid_rock(tex3d_tile_id(level, vx - 1, vz - 1));
    int r10 = solid_rock(tex3d_tile_id(level, vx,     vz - 1));
    int r01 = solid_rock(tex3d_tile_id(level, vx - 1, vz));
    int r11 = solid_rock(tex3d_tile_id(level, vx,     vz));

    if (r00 || r10 || r01 || r11) {
        /*
         * Take the TALLEST of the rock tiles meeting here, not just any one
         * of them. A corner sits between up to four columns, and since the
         * dip varies by a few thousandths of a block from tile to tile those
         * columns are not exactly equal. Using an arbitrary one would leave
         * the roof a hair *below* the tallest wall beside it, and that gap
         * is a slit you can see sky through at grazing angles. The max can
         * only ever sit on or above every wall it meets, so it cannot open
         * one.
         */
        double h = 0.0;

        if (r00) { double v = world3d_cave_wall_height(level, vx - 1, vz - 1); if (v > h) h = v; }
        if (r10) { double v = world3d_cave_wall_height(level, vx,     vz - 1); if (v > h) h = v; }
        if (r01) { double v = world3d_cave_wall_height(level, vx - 1, vz);     if (v > h) h = v; }
        if (r11) { double v = world3d_cave_wall_height(level, vx,     vz);     if (v > h) h = v; }

        return h;
    }

    double n = vnoise(vx * 0.42, vz * 0.42, 0xCA7Eu);
    double base = (double) world3d_cave_wall_height(level, vx, vz);

    return base + 0.02 + 0.13 * n;
}


PRIVATE double cave_corner_height(const Level* level, int vx, int vz) {
    return cave_corner_height_uncached(level, vx, vz);
}


PUBLIC double world3d_cave_ceiling_height(const Level* level, double wx, double wz) {
    int tx = (int) floor(wx);
    int tz = (int) floor(wz);
    double u = wx - tx;
    double v = wz - tz;

    double h00 = cave_corner_height(level, tx,     tz);
    double h10 = cave_corner_height(level, tx + 1, tz);
    double h01 = cave_corner_height(level, tx,     tz + 1);
    double h11 = cave_corner_height(level, tx + 1, tz + 1);

    double top = h00 + (h10 - h00) * u;
    double bot = h01 + (h11 - h01) * u;
    double base = top + (bot - top) * v;

    /* Narrow 1-wide corridors have all four corners on walls (open = 0) and
     * keep a flush y = 1 roof; open caverns hang rocky bellies and domes. */
    int freeCorners = (h00 > 1.0 ? 1 : 0) + (h10 > 1.0 ? 1 : 0)
                    + (h01 > 1.0 ? 1 : 0) + (h11 > 1.0 ? 1 : 0);
    double open = freeCorners * 0.25;
    double pillow = fastmath_sin(M_PI * u) * fastmath_sin(M_PI * v);
    double sub = fastmath_sin(2.0 * M_PI * u) * fastmath_sin(2.0 * M_PI * v);
    double n = vnoise(wx * 1.1, wz * 1.1, 0x5A1Au);
    double relief = pillow * (-(0.04 + 0.16 * n) + 0.05 * sub) * open;
    double h = base + relief;

    if (h < WORLD3D_CAVE_CEIL_MIN) h = WORLD3D_CAVE_CEIL_MIN;
    if (h > WORLD3D_CAVE_CEIL_MAX) h = WORLD3D_CAVE_CEIL_MAX;
    return h;
}


PUBLIC void world3d_cave_ceiling_normal(const Level* level, double wx, double wz,
                                      double* nx, double* ny, double* nz) {
    const double e = 0.03;
    double dhdx = (world3d_cave_ceiling_height(level, wx + e, wz)
                 - world3d_cave_ceiling_height(level, wx - e, wz)) / (2.0 * e);
    double dhdz = (world3d_cave_ceiling_height(level, wx, wz + e)
                 - world3d_cave_ceiling_height(level, wx, wz - e)) / (2.0 * e);
    double len = sqrt(dhdx * dhdx + 1.0 + dhdz * dhdz);

    /* Visible face points down into the cavern. */
    *nx = dhdx / len;
    *ny = -1.0 / len;
    *nz = dhdz / len;
}


/* --- distant linked views: surface from sky, sky island from surface --- */


PRIVATE uint32_t blend_rgb(uint32_t a, uint32_t b, int num, int den) {
    int ar = (int) ((a >> 16) & 255u), ag = (int) ((a >> 8) & 255u), ab = (int) (a & 255u);
    int br = (int) ((b >> 16) & 255u), bg = (int) ((b >> 8) & 255u), bb = (int) (b & 255u);
    int r = ar + (br - ar) * num / den;
    int g = ag + (bg - ag) * num / den;
    int bl = ab + (bb - ab) * num / den;

    return ((uint32_t) (r << 16)) | ((uint32_t) (g << 8)) | (uint32_t) bl;
}


PRIVATE uint32_t shade_rgb(uint32_t c, int pct) {
    int r = (int) (((c >> 16) & 255u) * pct / 100);
    int g = (int) (((c >> 8) & 255u) * pct / 100);
    int b = (int) ((c & 255u) * pct / 100);

    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return ((uint32_t) (r << 16)) | ((uint32_t) (g << 8)) | (uint32_t) b;
}


PUBLIC uint32_t world3d_surface_aerial_color(const Level* surf, double wx, double wz, int tick) {
    int tx = (int) floor(wx);
    int tz = (int) floor(wz);

    /*
     * Past the map edge the surface does not stop - that is the whole point
     * of the endless sea - so the aerial view must keep drawing water out
     * there, with the same moving swell as inside the map. It used to return
     * one flat colour, which is why the sea under the sky island looked like
     * a painted blue slab instead of water.
     */
    if (tx < 0 || tz < 0 || tx >= surf->w || tz >= surf->h) {
        double wave = fastmath_sin(wx * 0.21 + wz * 0.13 + tick * 0.045)
                    + 0.62 * fastmath_sin(wx * -0.11 + wz * 0.27 - tick * 0.031)
                    + 0.38 * fastmath_sin(wx * 0.34 - wz * 0.19 + tick * 0.017);
        int grain = (int) (tex3d_hash2(tx, tz, 0x3A17u) % 5u) - 2;
        int pct = 95 + (int) (wave * 3.2) + grain;

        return shade_rgb(TERR_RGB(56, 108, 188), pct);
    }

    TileId id = (TileId) surf->tiles[tx + tz * surf->w];
    unsigned int h = tex3d_hash2(tx, tz, 0xAE11u);
    int var = 94 + (int) (h % 13u);
    double u = wx - tx, v = wz - tz;
    uint32_t grass = tex3d_pal_rgb[GETCOLOR(surf->grassColor)];
    uint32_t dirt = tex3d_pal_rgb[GETCOLOR(surf->dirtColor)];
    uint32_t sand = tex3d_pal_rgb[GETCOLOR(surf->sandColor)];

    switch (id) {
        case TILE_WATER: {
            /*
             * From sixty blocks up the sea has to read as moving water, not
             * a flat blue field. The old swell ran +/-6% at four cycles per
             * block, which aliases to a near-constant value once a pixel
             * covers many tiles, so the whole far surface froze into one
             * colour. Two changes fix that: a longer swell sampled per pixel
             * (so neighbouring pixels land on visibly different phases) and
             * a much larger amplitude, which survives the distance haze.
             */
            double wave = fastmath_sin(wx * 0.21 + wz * 0.13 + tick * 0.045)
                        + 0.62 * fastmath_sin(wx * -0.11 + wz * 0.27 - tick * 0.031)
                        + 0.38 * fastmath_sin(wx * 0.34 - wz * 0.19 + tick * 0.017);
            int grain = (int) (tex3d_hash2(tx, tz, 0x3A17u) % 5u) - 2;
            int pct = 95 + (int) (wave * 3.2) + grain;
            boolean shore = tex3d_tile_id(surf, tx + 1, tz) != TILE_WATER
                         || tex3d_tile_id(surf, tx - 1, tz) != TILE_WATER
                         || tex3d_tile_id(surf, tx, tz + 1) != TILE_WATER
                         || tex3d_tile_id(surf, tx, tz - 1) != TILE_WATER;

            return shade_rgb(TERR_RGB(56, 108, 188), shore ? pct + 8 : pct);
        }
        case TILE_TREE: {
            /* Rounded dark canopy dot over the grass so forests read from above. */
            double du = u - 0.5, dv = v - 0.5;
            double r2 = du * du + dv * dv;
            uint32_t leaf = blend_rgb(grass, TERR_RGB(42, 94, 38), 72, 100);

            if (r2 < 0.10) leaf = shade_rgb(leaf, 108);
            else if (r2 > 0.22) leaf = shade_rgb(leaf, 90);
            return shade_rgb(leaf, var);
        }
        case TILE_SAND:
        case TILE_CACTUS:
        case TILE_CACTUS_SAPLING: {
            uint32_t c = shade_rgb(sand, 92 + (int) (h % 9u));

            if (id == TILE_CACTUS && fabs(u - 0.5) < 0.22 && fabs(v - 0.5) < 0.22) {
                c = TERR_RGB(52, 112, 48);
            }
            return c;
        }
        case TILE_ROCK:
        case TILE_HARD_ROCK:
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE: {
            float mh = world3d_mountain_height(surf, tx, tz);
            uint32_t rock = tex3d_pal_rgb[GETCOLOR(444)];

            if (mh >= 3.0f) rock = blend_rgb(rock, tex3d_pal_rgb[GETCOLOR(555)], 45, 100);
            else if (mh >= 2.0f) rock = blend_rgb(rock, tex3d_pal_rgb[GETCOLOR(555)], 22, 100);
            return shade_rgb(rock, var);
        }
        case TILE_DIRT:
            return shade_rgb(dirt, var);
        case TILE_FARMLAND:
            return shade_rgb(dirt, ((int) (u * 6.0) & 1) ? 78 : 88);
        case TILE_WHEAT:
            return blend_rgb(shade_rgb(dirt, 85), TERR_RGB(196, 178, 74), 65, 100);
        case TILE_FLOWER: {
            uint32_t c = shade_rgb(grass, var);

            if (fabs(u - 0.5) < 0.18 && fabs(v - 0.5) < 0.18) {
                c = (h & 1u) ? TERR_RGB(226, 214, 90) : TERR_RGB(232, 232, 232);
            }
            return c;
        }
        case TILE_LAVA: {
            int fl = (int) (8.0 * fastmath_sin(tick * 0.12 + wx * 3.0 + wz * 2.0));

            return TERR_RGB(228, 102 + fl, 34);
        }
        case TILE_HOLE:
            return TERR_RGB(48, 34, 24);
        case TILE_STAIRS_UP:
        case TILE_STAIRS_DOWN: {
            boolean rim = u < 0.2 || u > 0.8 || v < 0.2 || v > 0.8;

            return rim ? TERR_RGB(138, 138, 146) : TERR_RGB(72, 72, 80);
        }
        default:
            return shade_rgb(grass, var);
    }
}


PUBLIC uint32_t world3d_sky_underside_color(const Level* sky, double wx, double wz,
                                          boolean* outHit) {
    int tx = (int) floor(wx);
    int tz = (int) floor(wz);

    *outHit = false;

    if (tx < 0 || tz < 0 || tx >= sky->w || tz >= sky->h) return 0;

    TileId id = (TileId) sky->tiles[tx + tz * sky->w];
    double u = wx - tx, v = wz - tz;

    if (id == TILE_INFINITE_FALL) {
        /* Rounded cotton lobes overhang the rim by up to ~0.16 blocks just
         * like the real 3D skirt (4 lobes per edge), softening the island
         * silhouette against the daytime sky. */
        STATIC const int lx[4] = {0, 1, 0, -1};
        STATIC const int lz[4] = {-1, 0, 1, 0};

        for (int d = 0; d < 4; ++d) {
            int qx = tx + lx[d], qz = tz + lz[d];

            if (!world3d_is_cloud_mass(sky, qx, qz)) continue;

            double dist = d == 0 ? v : (d == 2 ? 1.0 - v : (d == 1 ? 1.0 - u : u));
            double along = (d & 1) ? v : u;
            double lobe = 0.5 - 0.5 * fastmath_cos(2.0 * M_PI * along * 4.0);

            if (dist < 0.04 + 0.12 * lobe) {
                *outHit = true;
                return shade_rgb(TERR_RGB(240, 244, 252), 95 + (int) (5.0 * lobe));
            }
        }
        return 0;
    }

    if (id != TILE_CLOUD && id != TILE_CLOUD_CACTUS && id != TILE_STAIRS_DOWN) return 0;

    *outHit = true;

    STATIC const int nx[4] = {0, 1, 0, -1};
    STATIC const int nz[4] = {-1, 0, 1, 0};
    int openSides = 0;
    double lobe = 0.0;
    double inward = 0.0;

    for (int d = 0; d < 4; ++d) {
        int qx = tx + nx[d], qz = tz + nz[d];

        if (qx < 0 || qz < 0 || qx >= sky->w || qz >= sky->h
            || sky->tiles[qx + qz * sky->w] == TILE_INFINITE_FALL) {
            double along = (d & 1) ? v : u;
            double into = d == 0 ? v : (d == 2 ? 1.0 - v : (d == 1 ? 1.0 - u : u));

            ++openSides;
            lobe += 0.5 - 0.5 * fastmath_cos(2.0 * M_PI * along * 4.0);
            if (into > inward) inward = into;
        }
    }

    double n = vnoise(wx * 0.8, wz * 0.8, 0x517Du) * 0.65
             + vnoise(wx * 1.9 + 3.0, wz * 1.9 + 7.0, 0x517Eu) * 0.35;
    uint32_t c;

    if (openSides > 0 && inward < 0.80) {
        /* Sunlit outer cotton roll along the silhouette, wide enough to stay
         * legible when seen from ~10-20 blocks away on the surface. */
        int pct = 96 + (int) (4.0 * lobe / openSides);

        c = shade_rgb(TERR_RGB(248, 249, 252), pct);
        if (inward > 0.55) {
            int k = (int) ((inward - 0.55) / 0.25 * 45.0);

            c = blend_rgb(c, TERR_RGB(176, 190, 216), k, 100);
        }
    } else {
        /* Shaded keel inside the bright rim: cool slate-lavender billows give
         * the floating landmass readable volume against both blue sky and
         * white background cloud puffs. */
        double nk = (n - 0.28) / 0.44;
        int k;

        if (nk < 0.0) nk = 0.0;
        if (nk > 1.0) nk = 1.0;
        k = (int) (nk * 100.0);
        c = blend_rgb(TERR_RGB(104, 122, 158), TERR_RGB(198, 210, 232), k, 100);
        if (openSides > 0 && inward < 1.05) {
            int lip = (int) ((inward - 0.80) / 0.25 * 40.0);

            c = blend_rgb(TERR_RGB(142, 159, 190), c, lip, 40);
        }
    }

    if (id == TILE_STAIRS_DOWN && fabs(u - 0.5) < 0.32 && fabs(v - 0.5) < 0.32) {
        c = TERR_RGB(118, 122, 134);
    } else if (id == TILE_CLOUD_CACTUS && fabs(u - 0.5) < 0.16 && fabs(v - 0.5) < 0.16) {
        c = TERR_RGB(142, 162, 158);
    }

    return c;
}


/* The terrain and corner caches were removed: every height is now computed
 * on demand, so this module keeps no per-tile state at all. */
PUBLIC size_t world3d_cache_bytes(void) {
    return 0;
}
