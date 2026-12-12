/*
 * camera.c - The Camera class (see camera.h for the field-by-field story).
 *
 * Every method here is three arithmetic operations long, which is deliberate.
 * They are called from inside the rasterisers tens of thousands of times a
 * frame; the whole point of folding the loose camX/camZ/rSin/rCos globals
 * into a class is that the *caller* reads better, not that the callee does
 * more. In Java the JIT would inline all of them. C has no JIT, so this file
 * keeps them trivially inlinable (no branches on the hot paths, no stores)
 * and lets the optimiser do the same job at -O2.
 */
#include "camera.h"

#include <math.h>

#include "../../utils/javalang.h"


/* Rotates a world point into camera space. See camera.h for the axes. */
PRIVATE void camera_to_view(Camera* this, double x, double z,
                            double* outR, double* outD) {
    double dx = x - this->x;
    double dz = z - this->z;

    *outR = dx * this->cos + dz * this->sin;
    *outD = dx * this->sin - dz * this->cos;
}


PRIVATE double camera_screen_x(Camera* this, double r, double d) {
    return this->xCenter + r / d * this->fov;
}


PRIVATE double camera_screen_y(Camera* this, double h, double d) {
    return this->yCenter - h / d * this->fov;
}


PRIVATE double camera_inv_depth(Camera* this, double d) {
    (void) this;

    return 1.0 / d;
}


/*
 * The horizontal ray through offset xd, in world units per unit of depth.
 *
 * A point at depth d along this ray sits at
 *
 *     (x + d * (sin + xd * cos),  z + d * (xd * sin - cos))
 *
 * so the direction alone is (sin + xd*cos, xd*sin - cos). This is the single
 * place that formula lives; the floor caster, the sky dome and the aerial
 * view all used to spell it out by hand.
 */
PRIVATE Vec2 camera_ray(Camera* this, double xd) {
    return vec2_make(this->sin + xd * this->cos,
                     xd * this->sin - this->cos);
}


/*
 * Depth of the floor plane (y = 0) along the ray through offset yd.
 *
 * The eye is at height y; a point on the ray at depth d drops to
 * y - d * yd, which is zero when d = y / yd. Rows below the horizon
 * (yd > 0) are floor, rows at or above it are not, and the caller tests yd
 * itself rather than asking here.
 */
PRIVATE double camera_row_depth(Camera* this, double yd) {
    return this->y / yd;
}


PRIVATE void camera_set_position(Camera* this, double x, double y, double z) {
    this->x = x;
    this->y = y;
    this->z = z;
}


/* Caches sin/cos. Call once per frame, before anything asks to_view(). */
PRIVATE void camera_set_yaw(Camera* this, double yaw) {
    this->yaw = yaw;
    this->sin = sin(yaw);
    this->cos = cos(yaw);
}


PRIVATE void camera_set_viewport(Camera* this, double xCenter, double yCenter, double fov) {
    this->xCenter = xCenter;
    this->yCenter = yCenter;
    this->fov = fov;
}


PUBLIC void camera_init(Camera* this) {
    this->to_view    = camera_to_view;
    this->set_position = camera_set_position;
    this->set_yaw      = camera_set_yaw;
    this->set_viewport = camera_set_viewport;
    this->screen_x   = camera_screen_x;
    this->screen_y   = camera_screen_y;
    this->inv_depth  = camera_inv_depth;
    this->ray         = camera_ray;
    this->row_depth   = camera_row_depth;

    this->x = this->y = this->z = 0.0;
    this->yaw = 0.0;
    this->sin = 0.0;
    this->cos = 1.0;

    this->xCenter = 0.0;
    this->yCenter = 0.0;
    this->fov = 1.0;
}


