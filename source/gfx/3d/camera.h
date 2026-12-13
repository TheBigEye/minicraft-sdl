/*
 * camera.h - The Camera class: where the eye is, which way it looks, and how
 *            a world point becomes a pixel.
 *
 * LAYOUT: a Java class, not a vtable.
 *
 * This used to carry nine function pointers - to_view, screen_x, screen_y,
 * inv_depth, ray, row_depth, set_position, set_yaw, set_viewport - so that a
 * call would read `cam->screenX(cam, r, d)`. It read like Java and behaved
 * like nothing: every one of those names had exactly one implementation, and
 * the 170 places that touch the camera in view3d.c reached into x/y/z/yaw
 * directly anyway. A method table over one implementation is a dispatch
 * nobody chose and nobody could override, and it hid the one thing worth
 * hiding: which fields a caller is allowed to poke.
 *
 * So the layout is the Java one, spelled in the project's convention. The
 * state is public because Java's fields would be private and every read goes
 * through a getter - there is no such thing as a private field in this port,
 * so the getters are the contract and the fields are named as what they are.
 *
 *     camera_set_yaw(&cam, a);              // a += turn
 *     camera_view(&cam, x, z, &r, &d);      // rotate into camera space
 *     int sx = camera_screen_x(&cam, r, d); // project to a pixel column
 *
 * That is `this.yaw = a`, `this.toView(...)`, `this.screenX(...)` with the
 * receiver written out, which is the least a C port can do and still be
 * greppable.
 *
 * WHAT IS CACHED, AND WHY IT MATTERS
 *
 *   sin, cos   sin(yaw) and cos(yaw). Every view() call needs them and there
 *              are tens of thousands per frame; recomputing was the reason
 *              view3d.c used to do `sin(v3.cam.yaw)` by hand in a movement
 *              function that already had the cached pair available.
 *
 * The getters exist so that the cache can never drift: nothing outside this
 * file assigns sin or cos, and set_yaw() is the only door to yaw.
 *
 * WHAT EACH FIELD MEANS
 *
 *   x, z, y      camera position in blocks. `y` is the eye height above the
 *                floor, which is where the floor casting divides from.
 *   yaw          heading in radians. 0 looks north (-z), pi/2 east (+x).
 *   sin, cos     see above.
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

struct Camera {
    /* --- state, as Java would have it --- */
    double x, y, z;
    double yaw;
    double sin, cos;

    double xCenter, yCenter, fov;
};

/* Constructor: every field to its zero, sin/cos consistent with yaw = 0. */
PUBLIC void camera_create(Camera* this);

/*
 * Per-frame setters.
 *
 * set_yaw() is the only way in to yaw, and it is where sin/cos are cached.
 * Everything that reads the heading uses camera_sin()/camera_cos() so that
 * the cache cannot be skipped.
 */
PUBLIC void camera_set_position(Camera* this, double x, double y, double z);
PUBLIC void camera_set_yaw(Camera* this, double yaw);
PUBLIC void camera_set_viewport(Camera* this, double xCenter, double yCenter, double fov);

/* Adding to the heading, which is what a turn key does. */
PUBLIC void camera_turn(Camera* this, double delta);

/*
 * The cached trig. Java would expose them as fields; here they are the only
 * public way to read the cache, so a caller cannot reach for sin() again and
 * end up with a value that disagrees with the rest of the frame.
 */
PUBLIC double camera_sin(Camera* this);
PUBLIC double camera_cos(Camera* this);

/*
 * Rotates a world point into camera space. Java (Prelude): Camera's
 * projection matrix, applied by hand at every vertex.
 */
PUBLIC void camera_view(Camera* this, double x, double z,
                        double* outR, double* outD);

/*
 * Projects a camera-space point's column to a pixel X. Returns a double so
 * the caller keeps sub-pixel accuracy until it decides to round; the
 * rasterisers round with ceil(v - 0.5), which is what keeps two wall faces
 * that share a corner from each claiming or each dropping the column
 * between them.
 */
PUBLIC double camera_screen_x(Camera* this, double r, double d);

/*
 * Projects a height offset (world y minus eye y) at depth d to a pixel row.
 * Positive h is above the eye and lands above the horizon.
 */
PUBLIC double camera_screen_y(Camera* this, double h, double d);

/* 1/d, the reciprocal depth every inner loop interpolates. */
PUBLIC double camera_inv_depth(Camera* this, double d);

/*
 * The world-space direction of the ray through horizontal offset xd (in fov
 * units, i.e. (px + 0.5 - xCenter) / fov), ignoring height. Used by the
 * floor caster and the sky dome, both of which walk a ray out from the eye
 * until something stops it.
 */
PUBLIC Vec2 camera_ray(Camera* this, double xd);

/*
 * The depth at which the floor plane (y = 0) meets the ray through vertical
 * offset yd (in fov units, i.e. (row + 0.5 - yCenter) / fov). This is
 * camY / yd, and because yd is constant across a scanline this whole
 * division is too: one per row, not one per pixel.
 */
PUBLIC double camera_row_depth(Camera* this, double yd);

#endif /* GFX_3D_CAMERA_H_ */
