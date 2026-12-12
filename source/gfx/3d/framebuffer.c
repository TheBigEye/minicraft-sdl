/*
 * framebuffer.c - The Framebuffer class (see framebuffer.h).
 *
 * The three buffers are allocated together and freed together, which is the
 * one thing this class exists to guarantee: the old code allocated them in
 * view3d_init() and only freed them when an allocation failed, so any
 * session that pressed F7 leaked a few hundred kilobytes at shutdown.
 */
#include "framebuffer.h"

#include <string.h>

#include "m7math.h"


/*
 * Resets a pixel to "open sky": no colour, depth far enough away that the
 * first thing drawn anywhere claims it.
 *
 * Clearing to VIEW3D_FAR and not to -1 matters. -1 means "infinitely far,
 * leave alone"; VIEW3D_FAR means "nothing here yet, but a surface may be".
 * The floor pass tests `zBuf[idx] <= baseD` and skips, and the sky branch
 * tests `>= VIEW3D_FAR * 0.5f` before giving a pixel to the sky. Clearing
 * to -1 would make the floor pass skip every pixel and the picture would be
 * sky only.
 */
PRIVATE void framebuffer_clear(Framebuffer* this) {
    for (int i = 0; i < VIEW3D_PIXELS; ++i) {
        this->depth[i] = VIEW3D_FAR;
        this->tex[i] = 0;
    }
}


/*
 * The z-test, in one place.
 *
 * `stored < 0` is the "infinitely far" sentinel the sky branches use. It
 * must lose against everything, including a depth that is itself almost at
 * the far plane, so it is handled before the comparison rather than by
 * giving it a numeric value.
 */
PRIVATE boolean framebuffer_test_and_plot(Framebuffer* this, int idx,
                                          uint32_t colour, double depth) {
    float stored = this->depth[idx];

    if (stored >= 0.0f && (float) depth >= stored) return false;

    this->depth[idx] = (float) depth;
    this->tex[idx] = colour;

    return true;
}


PRIVATE void framebuffer_plot_raw(Framebuffer* this, int idx,
                                  uint32_t colour, double depth) {
    this->depth[idx] = (float) depth;
    this->tex[idx] = colour;
}


PRIVATE void framebuffer_plot_span(Framebuffer* this, int idx,
                                   uint32_t colour, double depth) {
    this->depth[idx] = (float) depth;
    this->tex[idx] = colour;
}


PRIVATE uint32_t framebuffer_colour_at(Framebuffer* this, int x, int y) {
    if (!this->rgb || x < 0 || x >= VIEW3D_W || y < 0 || y >= VIEW3D_H) return 0;

    return this->rgb[x + y * VIEW3D_W];
}


PRIVATE size_t framebuffer_bytes(Framebuffer* this) {
    if (!this->allocated) return 0;

    return (size_t) VIEW3D_PIXELS * (sizeof(uint32_t) * 2 + sizeof(float));
}


PUBLIC boolean framebuffer_create(Framebuffer* this) {
    this->clear         = framebuffer_clear;
    this->test_and_plot = framebuffer_test_and_plot;
    this->plot_raw      = framebuffer_plot_raw;
    this->plot_span     = framebuffer_plot_span;
    this->colour_at     = framebuffer_colour_at;
    this->bytes         = framebuffer_bytes;

    this->rgb   = new_array(uint32_t, VIEW3D_PIXELS);
    this->tex   = new_array(uint32_t, VIEW3D_PIXELS);
    this->depth = new_array(float, VIEW3D_PIXELS);

    if (!this->rgb || !this->tex || !this->depth) {
        framebuffer_free(this);
        return false;
    }

    memset(this->rgb, 0, VIEW3D_PIXELS * sizeof(uint32_t));
    this->allocated = true;

    return true;
}


PUBLIC void framebuffer_free(Framebuffer* this) {
    delete(this->rgb);
    delete(this->tex);
    delete(this->depth);

    this->allocated = false;
}
