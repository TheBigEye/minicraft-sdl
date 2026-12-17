/*
 * camera.c - The Camera class (see camera.h for the field-by-field story).
 *
 * Every method here is three arithmetic operations long, which is deliberate:
 * they are called from inside the rasterisers tens of thousands of times a
 * frame. Java's JIT would inline them. C has no JIT, so the trade is made
 * explicitly instead - each one is a plain function in its own translation
 * unit's header, so the optimiser inlines it at -O2 and a debug build can
 * still step into it. That is why there are no function pointers left: an
 * indirect call cannot be inlined, so the old layout was paying dispatch on
 * every one of these and getting nothing for it.
 */
#include "camera.h"

#include <math.h>

#include "../../utils/fastmath.h"
#include "../../utils/javalang.h"


PUBLIC void camera_create(Camera* this) {
    this->x = 0.0;
    this->y = 0.0;
    this->z = 0.0;

    this->yaw = 0.0;
    this->sin = 0.0;
    this->cos = 1.0;

    this->xCenter = 0.0;
    this->yCenter = 0.0;
    this->fov = 1.0;
}


PUBLIC void camera_set_position(Camera* this, double x, double y, double z) {
    this->x = x;
    this->y = y;
    this->z = z;
}


/* Caches sin/cos. Call once per frame, before anything asks to view(). */
PUBLIC void camera_set_yaw(Camera* this, double yaw) {
    this->yaw = yaw;
    this->sin = fastmath_sin(yaw);
    this->cos = fastmath_cos(yaw);
}


PUBLIC void camera_set_viewport(Camera* this, double xCenter, double yCenter, double fov) {
    this->xCenter = xCenter;
    this->yCenter = yCenter;
    this->fov = fov;
}


/*
 * Turns by delta. This is `this.yaw += delta` with the cache kept honest,
 * which is the reason it is not left to the caller: writing yaw directly
 * would leave sin/cos describing the heading from before the turn. The
 * setters above exist for the same reason - they are the only doors.
 */
PUBLIC void camera_turn(Camera* this, double delta) {
    camera_set_yaw(this, this->yaw + delta);
}


PUBLIC double camera_sin(Camera* this) {
    return this->sin;
}


PUBLIC double camera_cos(Camera* this) {
    return this->cos;
}


/* Rotates a world point into camera space. See camera.h for the axes. */
PUBLIC void camera_view(Camera* this, double x, double z,
                        double* outR, double* outD) {
    double dx = x - this->x;
    double dz = z - this->z;

    *outR = dx * this->cos + dz * this->sin;
    *outD = dx * this->sin - dz * this->cos;
}


PUBLIC double camera_screen_x(Camera* this, double r, double d) {
    return this->xCenter + r / d * this->fov;
}


PUBLIC double camera_screen_y(Camera* this, double h, double d) {
    return this->yCenter - h / d * this->fov;
}


PUBLIC double camera_inv_depth(Camera* this, double d) {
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
PUBLIC Vec2 camera_ray(Camera* this, double xd) {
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
PUBLIC double camera_row_depth(Camera* this, double yd) {
    return this->y / yd;
}
