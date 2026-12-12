/*
 * framebuffer.h - The Framebuffer class: three flat buffers and the z-test.
 *
 * Java (Prelude of the Chambered): `int[] pixels` and `float[] depth` on the
 * Bitmap3D. This class is that pair, plus the third buffer the mode grew
 * later. All three are indexed x + y * width and all three cover the same
 * VIEW3D_W x VIEW3D_H viewport:
 *
 *   rgb      the final lit 24-bit picture, 0x00RRGGBB. This is the only
 *            buffer the game ever reads (through render3d_rgb_at).
 *   tex      the unlit colour each pixel got from its geometry, already
 *            carrying its directional shade, plus one flag bit: bit 24 set
 *            means "this texel is open water", which the fog pass reads to
 *            keep the sea its own colour instead of dissolving it into sky.
 *            Colours are 24-bit, so the flag does not collide with anything.
 *   depth    forward depth in blocks for every pixel. VIEW3D_FAR (a large
 *            positive number) means "nothing here"; -1 means "something
 *            infinitely far away" and is what the sky branches on. The two
 *            are different: a far value is a surface that the floor pass
 *            may still overwrite, a -1 is a pixel the floor pass must leave
 *            alone because a wall or cloud already claimed it.
 *
 * Why the mode works this way at all: every pass (walls, banks, clouds,
 * ceilings, floors, sprites) writes depth as it goes, in any order it likes,
 * and only the last pass - post_process - turns the depth and the texel into
 * light. Nothing has to be drawn back to front for the picture to be right.
 *
 * The z-test itself is one method, testAndPlot(), because three of the five
 * passes used to spell it out slightly differently and the sprite pass had
 * it backwards for negative depths for a while. There is now one spelling.
 */
#ifndef GFX_3D_FRAMEBUFFER_H_
#define GFX_3D_FRAMEBUFFER_H_ 1

#include <stdint.h>

#include "../../utils/javalang.h"

#define VIEW3D_W 288
#define VIEW3D_H 176
#define VIEW3D_PIXELS (VIEW3D_W * VIEW3D_H)

/* Nothing can be drawn beyond this; a far larger than any real depth. */
#define VIEW3D_FAR 10000.0f

/* Bit 24 of a framebuffer texel: "this is open water". */
#define FB_FLAG_WATER 0x01000000u

typedef struct Framebuffer Framebuffer;

typedef void     (*framebuffer_clear_fn)      (Framebuffer* this);
typedef boolean  (*framebuffer_test_and_plot_fn)(Framebuffer* this, int idx,
                                                 uint32_t colour, double depth);
typedef void     (*framebuffer_plot_raw_fn)   (Framebuffer* this, int idx,
                                               uint32_t colour, double depth);
typedef void     (*framebuffer_plot_span_fn)  (Framebuffer* this, int idx,
                                               uint32_t colour, double depth);
typedef uint32_t (*framebuffer_colour_at_fn)  (Framebuffer* this, int x, int y);
typedef size_t   (*framebuffer_bytes_fn)      (Framebuffer* this);

struct Framebuffer {
    /* --- methods, installed by framebuffer_create() --- */

    /* Resets every pixel to "empty sky, far depth". */
    framebuffer_clear_fn clear;

    /*
     * The z-test every pass goes through. Writes only if the new depth is
     * nearer than what is already there, and returns whether it did.
     *
     * `depth` must be positive. A negative stored depth (-1, "infinitely
     * far") is treated as the furthest thing possible, so anything can
     * overwrite it - that is what the sky is.
     */
    framebuffer_test_and_plot_fn test_and_plot;

    /* Unconditional store, for passes that already know they won. */
    framebuffer_plot_raw_fn plot_raw;

    /*
     * Stores a whole horizontal span of one colour at one depth, for the
     * cave far-plane fill. Kept separate from plot_raw so the compiler can
     * turn it into a memset-like loop.
     */
    framebuffer_plot_span_fn plot_span;

    /* The finished pixel, 0x00RRGGBB. Out of range answers 0. */
    framebuffer_colour_at_fn colour_at;

    /* Bytes reserved by the three buffers, for the memory report. */
    framebuffer_bytes_fn bytes;

    /* --- state --- */

    uint32_t* rgb;
    uint32_t* tex;
    float* depth;

    boolean allocated;
};

/* Constructor: allocates all three buffers. Returns false if any failed. */
PUBLIC boolean framebuffer_create(Framebuffer* this);

/* Destructor: frees them and marks the object unusable. */
PUBLIC void framebuffer_free(Framebuffer* this);

#endif /* GFX_3D_FRAMEBUFFER_H_ */
