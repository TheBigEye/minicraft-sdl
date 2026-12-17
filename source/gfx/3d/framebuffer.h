/*
 * framebuffer.h - The Framebuffer class: three flat buffers and the z-test.
 *
 * Java (Prelude of the Chambered) has `int[] pixels` and `float[] depth` on the
 * Bitmap3D. This class is that pair plus a third buffer the mode grew later. All
 * three are indexed x + y * width and cover the same VIEW3D_W x VIEW3D_H viewport:
 *
 *   rgb      the final lit 24-bit picture, 0x00RRGGBB. The only buffer the game
 *            reads, through render3d_rgb_at.
 *   tex      the unlit colour each pixel got from its geometry, already carrying
 *            its directional shade, plus one flag: bit 24 set means "this texel is
 *            open water", which the fog pass reads to keep the sea its own colour
 *            instead of dissolving it into sky. Colours are 24-bit, so the flag
 *            collides with nothing.
 *   depth    forward depth in blocks per pixel. VIEW3D_FAR (a large positive
 *            number) means "nothing here"; -1 means "infinitely far away" and is
 *            what the sky branches on. The difference matters: a far surface may
 *            still be overwritten by the floor pass, while a -1 pixel must be left
 *            alone because a wall or cloud already claimed it.
 *
 * Every pass (walls, banks, clouds, ceilings, floors, sprites) writes depth as it
 * goes, in any order, and only the last one, post_process, turns depth and texel
 * into light. Nothing has to be drawn back to front for the picture to be right.
 *
 * The z-test is one method, testAndPlot(), because three of the five passes used to
 * spell it out slightly differently and the sprite pass had it backwards for
 * negative depths for a while.
 */
#ifndef GFX_3D_FRAMEBUFFER_H_
#define GFX_3D_FRAMEBUFFER_H_ 1

#include <stdint.h>

#include "../../utils/javalang.h"

/* 288x176 leaves the bottom 16 rows (HEIGHT - 16 .. HEIGHT) for the 2D HUD. */
#define VIEW3D_W 288
#define VIEW3D_H 176
#define VIEW3D_PIXELS (VIEW3D_W * VIEW3D_H)

/* Nothing can be drawn beyond this; a far larger than any real depth. */
#define VIEW3D_FAR 10000.0f

/* Bit 24 of a framebuffer texel: "this is open water". */
#define FB_FLAG_WATER 0x01000000u

typedef struct Framebuffer Framebuffer;

struct Framebuffer {
    /* --- state, as Java would have it --- */

    uint32_t* rgb;
    uint32_t* tex;
    float* depth;

    boolean allocated;
};

/* Constructor: allocates all three buffers. Returns false if any failed. */
PUBLIC boolean framebuffer_create(Framebuffer* this);

/* Destructor: frees them and marks the object unusable. */
PUBLIC void framebuffer_free(Framebuffer* this);

/* Resets every pixel to "empty sky, far depth". */
PUBLIC void framebuffer_clear(Framebuffer* this);

/*
 * The z-test every pass goes through. Writes only if the new depth is
 * nearer than what is already there, and returns whether it did.
 *
 * `depth` must be positive. A negative stored depth (-1, "infinitely far") is
 * treated as the furthest thing possible, so anything may overwrite it, which is
 * what the sky relies on.
 */
PUBLIC boolean framebuffer_test_and_plot(Framebuffer* this, int idx,
                                         uint32_t colour, double depth);

/* Unconditional store, for passes that already know they won. */
PUBLIC void framebuffer_plot_raw(Framebuffer* this, int idx,
                                 uint32_t colour, double depth);

/*
 * Stores a whole horizontal span of one colour at one depth, for the
 * cave far-plane fill. Kept separate from plot_raw so the compiler can
 * turn it into a memset-like loop.
 */
PUBLIC void framebuffer_plot_span(Framebuffer* this, int idx,
                                  uint32_t colour, double depth);

/* The finished pixel, 0x00RRGGBB. Out of range answers 0. */
PUBLIC uint32_t framebuffer_colour_at(Framebuffer* this, int x, int y);

/* Bytes reserved by the three buffers, for the memory report. */
PUBLIC size_t framebuffer_bytes(Framebuffer* this);


#endif /* GFX_3D_FRAMEBUFFER_H_ */
