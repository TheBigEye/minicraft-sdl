/*
 * lightgrid.h - The LightGrid class: the block lighting the 3D view shades by.
 *
 * Java: Level.renderLight() builds a light map over the visible screen
 * rectangle in the flat game; this is the 3D mode's own version of it, built
 * from the same two things the flat game uses - the sky/torch brightness of
 * each tile (get_light_radius and the depth of the level) and the coloured
 * light of nearby lava lakes, glowing ores and hostile mobs.
 *
 * The grid is a half-tile lattice over a 32x32-tile window around the
 * camera: LG_DIM x LG_DIM cells of 0.5 blocks. Half a block is the right
 * resolution because a torch is one tile wide and a floor pixel covers a
 * few centimetres up close - a per-tile grid would show the light stepping
 * at tile edges right under the camera.
 *
 * Values are fixed point, 0..1020 for 0..255, so that a cell can sum several
 * lights and saturate once at the end. Three channels, three arrays, because
 * a lava lake is orange and a beach at noon is not.
 *
 * The class owns the organisation and the origin of the window; building it
 * is GameRenderer's job (collect_lights + build_light_grid in the old code),
 * because only the renderer knows which entities and tiles are in frame.
 */
#ifndef GFX_3D_LIGHTGRID_H_
#define GFX_3D_LIGHTGRID_H_ 1

#include "../../utils/javalang.h"

/* Lattice resolution: 64 x 64 half-blocks = 32 x 32 tiles around the eye. */
#define LG_DIM   64
#define LG_TILES 32

/* Fixed point: 4 units of 0..255 per light level. */
#define LG_SCALE 4
#define LG_MAX   (255 * LG_SCALE)

typedef struct LightGrid LightGrid;

typedef void (*lightgrid_begin_fn) (LightGrid* this, int tileX, int tileZ);
typedef void (*lightgrid_add_fn)   (LightGrid* this, double x, double z,
                                    double radius, int r, int g, int b);
typedef void (*lightgrid_sample_fn)(LightGrid* this, double wx, double wz,
                                    int* outR, int* outG, int* outB);

struct LightGrid {
    /* --- methods, installed by lightgrid_create() --- */

    /*
     * Starts a frame: moves the window so that the camera's tile is at its
     * centre, and zeroes the cells. Everything the previous frame lit is
     * discarded - lights move.
     */
    lightgrid_begin_fn begin;

    /*
     * Adds one light. (x, z) is its centre in world blocks, `radius` in
     * blocks; the contribution falls off linearly to nothing at the rim and
     * saturates the cell, so ten torches in one spot are as bright as the
     * brightest one, not ten times brighter.
     */
    lightgrid_add_fn add;

    /*
     * Samples the grid at a world point, bilinearly, into 0..255 r/g/b.
     * Outside the window there is no light - which only ever happens for
     * geometry past the fog's full-opacity distance, so it cannot be seen.
     */
    lightgrid_sample_fn sample;

    /* --- state --- */

    unsigned short r[LG_DIM * LG_DIM];
    unsigned short g[LG_DIM * LG_DIM];
    unsigned short b[LG_DIM * LG_DIM];

    /* Tile coordinates of cell (0,0), i.e. the window's south-west corner. */
    int originX, originZ;
};

PUBLIC void lightgrid_create(LightGrid* this);

#endif /* GFX_3D_LIGHTGRID_H_ */
