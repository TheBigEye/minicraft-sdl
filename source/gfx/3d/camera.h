/*
 * camera.h - The Camera class: where the eye is, which way it looks, and how
 *            a world point becomes a pixel.
 *
 * This is the class the old renderer was missing. Its state used to be seven
 * loose fields on one struct (`camX`, `camZ`, `camY`, `rSin`, `rCos`,
 * `xCenter`, `yCenter`, `fov`) that every function reached into directly, so
 * every function had to know how the projection was spelled. Here it is one
 * object with the projection as a method, laid out the way Prelude of the
 * Chambered lays it out:
 *
 *     cam->toView(cam, x, z, &r, &d);          // rotate into camera space
 *     int sx = cam->screenX(cam, r, d);        // project to a pixel column
 *     double iz = cam->invDepth(cam, d);       // 1/z, the rasterisers' currency
 *
 * What each field means, since the names are terse and every rasteriser
 * depends on them:
 *
 *   x, z, y      camera position in blocks. `y` is the eye height above the
 *                floor, which is where the floor casting divides from.
 *   yaw          heading in radians. 0 looks north (-z), pi/2 east (+x).
 *   sin, cos     sin(yaw) and cos(yaw), cached once per frame. Every
 *                toView() call would otherwise recompute them; there are
 *                tens of thousands per frame.
 *   xCenter      the pixel column the view axis passes through, VIEW3D_W/2.
 *   yCenter      the pixel row of the horizon, VIEW3D_H/2 - 8. The -8 is
 *                what lifts the horizon off the middle of the viewport so
 *                the floor gets more of the screen than the sky, which is
 *                what the mode has always looked like.
 *   fov          the focal length in pixels: VIEW3D_H, chosen so one block
 *                across at one block away covers the full viewport height.
 *
 * The forward axis is (sin, -cos) and the right axis is (cos, sin). Those
 * two vectors are why "depth" d and "right" r mean what they mean here:
 *
 *     r = dx * cos + dz * sin        (positive = to the camera's right)
 *     d = dx * sin - dz * cos        (positive = straight ahead)
 *
 * Note that d is NOT Euclidean distance; it is the distance along the view
 * axis, which is exactly what a z-buffer wants and what makes the floor
 * divide a single constant per scanline instead of a per-pixel distance.
 *
 * C-only, like the rest of gfx/3d: the game never sees a Camera.
 */
#ifndef GFX_3D_CAMERA_H_
#define GFX_3D_CAMERA_H_ 1

#include "m7math.h"
#include "../../utils/javalang.h"

typedef struct Camera Camera;

typedef void        (*camera_to_view_fn)  (Camera* this, double x, double z,
                                           double* outR, double* outD);
typedef double      (*camera_screen_x_fn) (Camera* this, double r, double d);
typedef double      (*camera_screen_y_fn) (Camera* this, double h, double d);
typedef double      (*camera_inv_depth_fn)(Camera* this, double d);
typedef Vec2        (*camera_ray_fn)      (Camera* this, double xd);
typedef double      (*camera_row_depth_fn)(Camera* this, double yd);
typedef void        (*camera_set_position_fn)(Camera* this, double x, double y, double z);
typedef void        (*camera_set_yaw_fn)     (Camera* this, double yaw);
typedef void        (*camera_set_viewport_fn)(Camera* this, double xCenter, double yCenter,
                                              double fov);

struct Camera {
    /* --- methods, installed by camera_init() --- */

    /*
     * Rotates a world point into camera space. Java (Prelude): Camera's
     * projection matrix, applied by hand at every vertex.
     */
    camera_to_view_fn to_view;

    /*
     * Projects a camera-space point's column to a pixel X. Returns a double
     * so the caller keeps sub-pixel accuracy until it decides to round; the
     * rasterisers round with ceil(v - 0.5), which is what keeps two wall
     * faces that share a corner from each claiming or each dropping the
     * column between them.
     */
    camera_screen_x_fn screen_x;

    /*
     * Projects a height offset (world y minus eye y) at depth d to a pixel
     * row. Positive h is above the eye and lands above the horizon.
     */
    camera_screen_y_fn screen_y;

    /* 1/d, the reciprocal depth every inner loop interpolates. */
    camera_inv_depth_fn inv_depth;

    /*
     * The world-space direction of the ray through horizontal offset xd
     * (in fov units, i.e. (px + 0.5 - xCenter) / fov), ignoring height.
     * Used by the floor caster and the sky dome, both of which walk a ray
     * out from the eye until something stops it.
     */
    camera_ray_fn ray;

    /*
     * The depth at which the floor plane (y = 0) meets the ray through
     * vertical offset yd (in fov units, i.e. (row + 0.5 - yCenter) / fov).
     * This is camY / yd, and because yd is constant across a scanline this
     * whole division is too: one per row, not one per pixel.
     */
    camera_row_depth_fn row_depth;

    /* Per-frame setters. set_yaw() also caches sin/cos. */
    camera_set_position_fn set_position;
    camera_set_yaw_fn set_yaw;
    camera_set_viewport_fn set_viewport;

    /* --- state --- */

    double x, z, y;
    double yaw;
    double sin, cos;

    double xCenter, yCenter, fov;
};

/* Constructor. Installs every method above. */
PUBLIC void camera_init(Camera* this);

#endif /* GFX_3D_CAMERA_H_ */
