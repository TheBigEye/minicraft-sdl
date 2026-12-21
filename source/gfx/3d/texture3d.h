/*
 * texture3d.h - Minicraft-native tile textures and sky for the F7 view.
 *
 * C-only: replaces Prelude of the Chambered's Art atlas (walls.png,
 * floors.png, sky.png). Every wall, floor, bank and vegetation texture is
 * rasterised on demand by Minicraft's own Tile.render() implementations
 * from icons_spritesheet, keeping the original transition colours and
 * neighbour connector sprites, and memoised in a small direct-mapped cache.
 * Only the sky gradient/clouds/stars and mining cracks are procedural.
 */
#ifndef GFX_3D_TEXTURE3D_H_
#define GFX_3D_TEXTURE3D_H_ 1

#include <stdint.h>

#include "../../level/level.h"
#include "../../level/tile/tile.h"
#include "../../utils/javalang.h"

#define TEX3D_TEX_SIZE    16
#define TEX3D_TEX_PIXELS  (TEX3D_TEX_SIZE * TEX3D_TEX_SIZE)
#define TEX3D_TRANSPARENT 0xFFFFFFFFu

/* RGB (0x00RRGGBB) of Minicraft's 216-colour cube, matching game_init(). */
extern uint32_t tex3d_pal_rgb[256];

/* Three mining-crack stages overlaid on hurt walls: 0 = intact, >0 = darken. */
extern byte tex3d_crack_tex[3][TEX3D_TEX_PIXELS];

/*
 * What the renderer shows past the edge of the map.
 *
 * The surface is ringed with water by the generator, so continuing that water
 * outward makes the world read as an endless ocean instead of stopping at a
 * wall. The sky is not extended at all: past the island rim there is simply
 * nothing, which is what the cloud edge already suggests. Undercuts keep the
 * old solid rock so a cave never opens onto a bright horizontal plane.
 *
 * This is display only. level_get_tile() still answers TILE_ROCK out of bounds,
 * which is what keeps the player and mobs inside the map.
 */
PRIVATE inline TileId tex3d_far_tile_id(const Level* level) {
    if (level->depth == 0) return TILE_WATER;
    if (level->depth > 0) return TILE_INFINITE_FALL;
    return TILE_ROCK;
}


/*
 * Bounds-checked tile lookup identical to level_get_tile() (out of bounds
 * is TILE_ROCK) without a virtual call per raycast pixel.
 */
PRIVATE inline TileId tex3d_tile_id(const Level* level, int x, int z) {
    if (x < 0 || z < 0 || x >= level->w || z >= level->h) return TILE_ROCK;
    return (TileId) level->tiles[x + z * level->w];
}


/* Same lookup, but the outside of the map reads as open water, cloud or rock
 * depending on the level: what the camera should see, not what blocks. */
PRIVATE inline TileId tex3d_vis_tile_id(const Level* level, int x, int z) {
    if (x < 0 || z < 0 || x >= level->w || z >= level->h) return tex3d_far_tile_id(level);
    return (TileId) level->tiles[x + z * level->w];
}


/* And the same for a whole tile pointer, for the texture builders. */
PRIVATE inline Tile* tex3d_vis_tile_at(const Level* level, int x, int z) {
    return tile_tiles[tex3d_vis_tile_id(level, x, z)];
}


PRIVATE inline Tile* tex3d_tile_at(const Level* level, int x, int z) {
    return tile_tiles[tex3d_tile_id(level, x, z)];
}


/* Allocates the texture cache and scratch screen once; builds palette/cracks. */
PUBLIC void tex3d_art_init(void);

/* Drops all cached textures (called on level change / world reset). */
PUBLIC void tex3d_art_invalidate(void);

/* Releases the texture cache and the scratch screen the mode owns. */
PUBLIC void tex3d_art_free(void);

/*
 * 16x16 RGB floor texture at (tx, tz), rendered by Minicraft's real
 * Tile.render() with real neighbours (grass/sand/water/lava/hole/cloud
 * transition edges, sand footprints, farmland, stairs, animated liquids).
 * Vegetation tiles resolve to the ground underneath them (grass/sand/cloud/
 * farmland), since their plant is drawn separately as a 3D sprite.
 */
PUBLIC const uint32_t* tex3d_floor_texture(Level* level, int tx, int tz, TileId id);

/*
 * 16x16 RGB vertical wall face of a solid block (tx, tz) whose open side is
 * `openDir` (0 = +z south, 1 = -z north, 2 = -x west, 3 = +x east).
 * Uses Minicraft's rocktile_render / hardrocktile_render connectors: bright
 * top rim, seamless horizontal joins along coplanar and concave runs,
 * Minicraft end caps on convex mountain ends and dirt footing at the base.
 * Ore tiles overlay Minicraft's own ore nugget sprite on rock.
 */
PUBLIC const uint32_t* tex3d_wall_texture(Level* level, int tx, int tz, TileId id, int openDir);

/*
 * 16x16 cutout RGB sprite (TEX3D_TRANSPARENT where empty) of vegetation,
 * using Minicraft's exact sprites and colours: TILE_TREE (with neighbour bark
 * variants, no added trunk), TILE_CACTUS, TILE_CLOUD_CACTUS, saplings, TILE_FLOWER, TILE_TUSSOCK, TILE_WHEAT.
 */
PUBLIC const uint32_t* tex3d_vegetation_texture(Level* level, int tx, int tz, TileId id);

/*
 * 16x16 seamless interior texture (no edge transitions) of TILE_DIRT, TILE_SAND,
 * TILE_ROCK, TILE_HARD_ROCK or TILE_CLOUD: used for sunken bank lips, cave ceilings,
 * cloud billows and the fallback when the camera is inside rock.
 */
PUBLIC const uint32_t* tex3d_interior_texture(Level* level, TileId id);

/* Sky lookup for an uncovered pixel (POTC: Bitmap3D.postProcess sky branch). */
PUBLIC uint32_t tex3d_clear_sky_color(int depth, double elev);
/*
 * The brightness (0 for no star, else about 150..250) of the star in the sky
 * direction `angle` (radians of yaw) and `elev` (0 at the horizon to 1 straight up),
 * from a field of hashed points: the one the sky level is lit by. `steady` picks
 * the night sky of the surface, whose stars hardly blink, instead of the sky level's
 * stars, which blink all the time. `camX` shifts the field with the player: the sky
 * level passes the camera's x, the surface passes 0 so its stars stay put.
 */
PUBLIC int tex3d_star_level(double angle, double elev, double camX, int tick, boolean steady);

/*
 * How much of the sky is hidden by the low clouds in that direction, 0 (clear)
 * to 1 (as thick as they get): the part of tex3d_sky_color() that paints the
 * clouds, apart from it so the stars can be dimmed by the same clouds that cover
 * them instead of vanishing wherever a cloud begins. Only the surface has them.
 */
PUBLIC double tex3d_sky_cloud(double angle, double elev, double camX, double camZ, int tick);

PUBLIC uint32_t tex3d_sky_color(int depth, double angle, double elev, double camX, double camZ, int tick);

/* Bytes currently reserved by the texture cache (0 when not initialised). */
PUBLIC size_t tex3d_work_bytes(void);

/* Stable 2D integer hash -> 0..255. */
PUBLIC unsigned int tex3d_hash2(int x, int y, unsigned int seed);

#endif /* GFX_3D_TEXTURE3D_H_ */
