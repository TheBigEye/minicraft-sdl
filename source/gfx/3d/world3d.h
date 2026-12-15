/*
 * world3d.h - Volumetric 3D terrain profiles for the F7 view.
 *
 * Pure geometry / colour queries (no framebuffer access):
 *   - Full-block stepped voxel mountain terraces on surface rock massifs,
 *     strictly inside solid tiles so vanilla collision stays untouched,
 *     with a low rock podium around the surface up-stairs to the sky.
 *   - Continuous pillowy cloud-island domes and drooping edge billows for
 *     TILE_CLOUD tiles on the sky level.
 *   - Irregular vaulted cave ceilings sewn flush to y = 1 wall tops.
 *   - Distant aerial colours linking sky <-> surface along real world X/Z.
 */
#ifndef GFX_3D_WORLD3D_H_
#define GFX_3D_WORLD3D_H_ 1

#include <stdint.h>

#include "../../level/level.h"
#include "../../level/tile/tile.h"
#include "../../utils/javalang.h"

/* Terrace heights in blocks: full 1-block risers per step (eye = 0.68). */
#define WORLD3D_TIER_1 1.0f
#define WORLD3D_TIER_2 2.0f
#define WORLD3D_TIER_3 3.0f
#define WORLD3D_TIER_4 4.0f
#define WORLD3D_TIER_5 5.0f

/* Low rock podium around surface TILE_STAIRS_UP so sky stairs stay visible. */
#define WORLD3D_STAIR_RING_H 0.42f

/* Cloud island vertical profile (blocks relative to floor y = 0). */
#define WORLD3D_CLOUD_SUBDIV  6
#define WORLD3D_CLOUD_KEEL_Y (-0.56f)

/*
 * Height of the solid rock columns that form cave walls, i.e. the plane the
 * ceiling is sewn onto. It was 1.0 (one block); 1.5 is one and a half, which
 * raises every cave roof by half a block and keeps the 0.68 eye height well
 * clear of it. World units are blocks, so this is a plain scalar.
 *
 * Raising this alone is not enough: world3d_mountain_height() must report the
 * same value for cave rock or the walls stop at the old plane and the ceiling
 * floats above a gap. Both read this constant.
 */
#define WORLD3D_CAVE_WALL_H 1.5

/*
 * Caves are not uniformly tall: regions where the rock sits lower make the
 * space feel like a real cave rather than a corridor of fixed height. A
 * low-frequency noise field dips the local wall/roof plane by up to this much
 * over stretches of roughly ten blocks, so you walk from an open chamber into
 * a low tunnel and out again.
 *
 * A quarter of a block. The literal reading ("1.5 game pixels") was tried
 * first and measured at 0.7% of the frame: technically present, visually
 * invisible. A quarter block is the smallest amount that reads as a change of
 * place while walking, and it keeps the roof (min 1.25 - relief) comfortably
 * above the 0.68 eye height.
 */
#define WORLD3D_CAVE_LOW_DIP 0.25

/* Cave ceiling relief bounds, measured in the same units, so they ride on top
 * of the local wall height and stay safely above the 0.68 eye height. */
#define WORLD3D_CAVE_CEIL_MIN (WORLD3D_CAVE_WALL_H - WORLD3D_CAVE_LOW_DIP - 0.15)
#define WORLD3D_CAVE_CEIL_MAX (WORLD3D_CAVE_WALL_H + 0.22)

/*
 * Virtual altitude gap for the distant linked sky <-> surface views.
 *
 * This is how far below the sky island the surface plane sits. It is a
 * deliberate cheat - the two levels are the same size, so the real distance
 * would be zero - and it sets how much of the overworld you can see when
 * you look down off the edge of a cloud island.
 */
#define WORLD3D_LINK_ALTITUDE 9.0

/* Drops cached terrace / corner / ceiling heights (each rendered frame). */
PUBLIC void world3d_forget_level(void);

/*
 * Height of a solid rock/ore tile's top platform:
 *   - non-solid tile: 0.0f
 *   - underground (depth < 0): always 1.0f (flush with the cave ceiling)
 *   - out of bounds: 2.0f (map border stays sealed)
 *   - surface near sky up-stairs: low 0.42f podium (1.0f outer transition)
 *   - other surface / sky rock: full-block terraces 1.0 .. 5.0 from thickness
 */
PUBLIC float world3d_mountain_height(const Level* level, int tx, int tz);

/* True when (tx, tz) is walkable cloud-mass surface on the sky island. */
PUBLIC boolean world3d_is_cloud_mass(const Level* level, int tx, int tz);

/*
 * Continuous domed cloud height at world (wx, wz) inside a TILE_CLOUD tile.
 * Shared tile edges evaluate the exact same corner heights (the interior
 * pillow term vanishes on edges), so adjacent tiles have zero cracks.
 */
PUBLIC double world3d_cloud_height(const Level* level, double wx, double wz);

/* Smooth upward surface normal (unit vector) of the cloud dome at (wx, wz). */
PUBLIC void world3d_cloud_normal(const Level* level, double wx, double wz,
                               double* nx, double* ny, double* nz);

/*
 * Rounded cotton billow cross-section along a void-facing cloud edge.
 * `along` is in [0, 1] from grid vertex (vx0, vz0) to (vx1, vz1).
 * Writes outward bulge (blocks beyond the tile edge) at three heights.
 */
PUBLIC void world3d_cloud_billow(int vx0, int vz0, int vx1, int vz1, double along,
                               double* outTop, double* outMid, double* outBot);

/*
 * Irregular cave ceiling height in [0.85, 1.22] over an open underground tile.
 * Corners touching solid rock sit at exactly 1.0, matching wall tops without
 * cracks; interior cavern tiles hang rocky bellies and shallow vaults.
 */
/* Local height of the cave's rock columns / roof plane at this tile. Sits
 * between WORLD3D_CAVE_WALL_H - WORLD3D_CAVE_LOW_DIP and WORLD3D_CAVE_WALL_H,
 * varying smoothly so neighbouring tiles agree at their shared edge. */
PUBLIC float world3d_cave_wall_height(const Level* level, int tx, int tz);

PUBLIC double world3d_cave_ceiling_height(const Level* level, double wx, double wz);

/* Downward-facing unit normal of the cave ceiling at (wx, wz). */
PUBLIC void world3d_cave_ceiling_normal(const Level* level, double wx, double wz,
                                      double* nx, double* ny, double* nz);

/* Distant top-down colour of the real surface world at (wx, wz). */
PUBLIC uint32_t world3d_surface_aerial_color(const Level* surf, double wx, double wz, int tick);

/*
 * Underside colour of the real sky island seen from the surface at (wx, wz).
 * Sets *outHit = false over void / out of bounds (daytime sky shows through).
 */
PUBLIC uint32_t world3d_sky_underside_color(const Level* sky, double wx, double wz,
                                          boolean* outHit);

/* Bytes of world3d static state (0: heights are computed on demand). */
PUBLIC size_t world3d_cache_bytes(void);

#endif /* GFX_3D_WORLD3D_H_ */
