#ifndef MINICRAFT_VIEWPORT_H
#define MINICRAFT_VIEWPORT_H

#include <stdint.h>

typedef struct {
    int x, y, w, h;
} Viewport;

/* Fit inside the output with the original aspect ratio, rounding down so
 * neither edge can exceed the surface. Accept only positive dimensions. */
static inline Viewport viewport_fit(int sw, int sh, int dw, int dh) {
    Viewport result = {0, 0, 0, 0};
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) {
        return result;
    }
    if ((int64_t)dw * sh <= (int64_t)dh * sw) {
        result.w = dw;
        result.h = (int)((int64_t)dw * sh / sw);
    } else {
        result.w = (int)((int64_t)dh * sw / sh);
        result.h = dh;
    }
    if (!result.w) result.w = 1;
    if (!result.h) result.h = 1;
    result.x = (dw - result.w) / 2;
    result.y = (dh - result.h) / 2;
    return result;
}

/* Edges of the destination interval for a source pixel. Rounding up
 * reproduces nearest-neighbor sampling floor(dest_pixel * src / dest).
 * Some intervals are empty when downscaling. */
static inline int viewport_edge(int pixel, int src, int dst) {
    return (int)(((int64_t)pixel * dst + src - 1) / src);
}

#endif
