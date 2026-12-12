/*
 * lightgrid.c - The LightGrid class (see lightgrid.h).
 *
 * Three functions, all of them straightforward: clear, add a light, sample
 * bilinearly. The interesting decisions are in the falloff and in what
 * "outside the window" answers, and both are commented where they happen.
 */
#include "lightgrid.h"

#include "../color.h"


PRIVATE int clamp255(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return v;
}


typedef struct {
    int i0, i1;
    int f;
    boolean inside;
} LightGridCell;


PRIVATE void lightgrid_begin(LightGrid* this, int tileX, int tileZ) {
    this->originX = tileX - LG_TILES / 2;
    this->originZ = tileZ - LG_TILES / 2;

    for (int i = 0; i < LG_DIM * LG_DIM; ++i) {
        this->r[i] = 0;
        this->g[i] = 0;
        this->b[i] = 0;
    }
}


/*
 * Adds a light, with linear falloff to zero at `radius`.
 *
 * The contribution is computed as a fraction of the radius in fixed point
 * and multiplied by the light's colour, then added saturating - so two
 * overlapping torches brighten a wall, but not without limit, and a lava
 * lake next to a torch does not blow out the floor white.
 */
PRIVATE void lightgrid_add(LightGrid* this, double x, double z,
                           double radius, int r, int g, int b) {
    if (radius <= 0.0) return;

    double invRadius = 1.0 / radius;

    /* Only the cells inside the light's box can be lit. */
    int i0 = (int) ((x - radius) * 2.0) - this->originX * 2;
    int i1 = (int) ((x + radius) * 2.0) - this->originX * 2;
    int j0 = (int) ((z - radius) * 2.0) - this->originZ * 2;
    int j1 = (int) ((z + radius) * 2.0) - this->originZ * 2;

    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 > LG_DIM - 1) i1 = LG_DIM - 1;
    if (j1 > LG_DIM - 1) j1 = LG_DIM - 1;

    for (int j = j0; j <= j1; ++j) {
        double cz = this->originZ + (j + 0.5) * 0.5;
        double dz = cz - z;
        double dz2 = dz * dz;

        for (int i = i0; i <= i1; ++i) {
            double cx = this->originX + (i + 0.5) * 0.5;
            double dx = cx - x;
            double d = __builtin_sqrt(dx * dx + dz2);

            if (d >= radius) continue;

            int amount = (int) ((1.0 - d * invRadius) * LG_MAX);
            int idx = i + j * LG_DIM;

            int nr = this->r[idx] + r * amount / 255;
            int ng = this->g[idx] + g * amount / 255;
            int nb = this->b[idx] + b * amount / 255;

            this->r[idx] = (unsigned short) (nr > LG_MAX ? LG_MAX : nr);
            this->g[idx] = (unsigned short) (ng > LG_MAX ? LG_MAX : ng);
            this->b[idx] = (unsigned short) (nb > LG_MAX ? LG_MAX : nb);
        }
    }
}


/*
 * Bilinear sample at world (wx, wz), converted back to 0..255.
 *
 * Outside the window the answer is full dark. That is not a bug: the fog
 * reaches full opacity before the far plane and the grid covers 16 blocks in
 * every direction, so the only geometry that can ask is already washed out.
 * Returning a mid-grey instead would make distant walls glow.
 */
PRIVATE void lightgrid_sample(LightGrid* this, double wx, double wz,
                              int* outR, int* outG, int* outB) {
    double fx = wx * 2.0 - this->originX * 2 - 0.5;
    double fz = wz * 2.0 - this->originZ * 2 - 0.5;

    int x0 = (int) __builtin_floor(fx);
    int z0 = (int) __builtin_floor(fz);

    if (x0 < 0 || z0 < 0 || x0 >= LG_DIM - 1 || z0 >= LG_DIM - 1) {
        *outR = *outG = *outB = 0;
        return;
    }

    double tx = fx - x0;
    double tz = fz - z0;

    int i00 = x0 + z0 * LG_DIM;
    int i10 = i00 + 1;
    int i01 = i00 + LG_DIM;
    int i11 = i01 + 1;

    double w00 = (1.0 - tx) * (1.0 - tz);
    double w10 = tx * (1.0 - tz);
    double w01 = (1.0 - tx) * tz;
    double w11 = tx * tz;

    int r = (int) (this->r[i00] * w00 + this->r[i10] * w10
                 + this->r[i01] * w01 + this->r[i11] * w11);
    int g = (int) (this->g[i00] * w00 + this->g[i10] * w10
                 + this->g[i01] * w01 + this->g[i11] * w11);
    int b = (int) (this->b[i00] * w00 + this->b[i10] * w10
                 + this->b[i01] * w01 + this->b[i11] * w11);

    *outR = clamp255(r / LG_SCALE);
    *outG = clamp255(g / LG_SCALE);
    *outB = clamp255(b / LG_SCALE);
}


PUBLIC void lightgrid_create(LightGrid* this) {
    this->begin  = lightgrid_begin;
    this->add    = lightgrid_add;
    this->sample = lightgrid_sample;

    this->originX = 0;
    this->originZ = 0;
}
