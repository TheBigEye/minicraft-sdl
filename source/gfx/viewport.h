/*
 * viewport.h - Letterboxing maths for the DOS build (-DDOS_VIEWPORT).
 *
 * C-only, there is no Java counterpart. A VBE mode can come back with a
 * different size than the one requested, so renderer.c maps the fixed internal
 * resolution onto whatever surface it got: viewport_fit() centres the
 * largest image that keeps the aspect ratio, and viewport_edge() gives the
 * destination interval of each source pixel.
 */
#ifndef GFX_VIEWPORT_H_
#define GFX_VIEWPORT_H_ 1

#include <stdint.h>

#include "../utils/javalang.h"

typedef struct Viewport Viewport;

struct Viewport {
    int x, y, w, h;
};


/*
 * Fits a `sw` x `sh` image inside a `dw` x `dh` output with the original
 * aspect ratio, rounding down so neither edge can exceed the surface.
 * Accepts only positive dimensions; anything else gives an empty viewport.
 */
STATIC inline Viewport viewport_fit(int sw, int sh, int dw, int dh) {
    Viewport result = {0, 0, 0, 0};

    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) {
        return result;
    }

    if ((int64_t) dw * sh <= (int64_t) dh * sw) {
        result.w = dw;
        result.h = (int) ((int64_t) dw * sh / sw);

    } else {
        result.w = (int) ((int64_t) dh * sw / sh);
        result.h = dh;
    }

    if (!result.w) result.w = 1;
    if (!result.h) result.h = 1;

    result.x = (dw - result.w) / 2;
    result.y = (dh - result.h) / 2;

    return result;
}


/*
 * Edge of the destination interval for a source pixel. Rounding up
 * reproduces nearest-neighbor sampling floor(dest_pixel * src / dest).
 * Some intervals are empty when downscaling.
 */
STATIC inline int viewport_edge(int pixel, int src, int dst) {
    return (int) (((int64_t) pixel * dst + src - 1) / src);
}

#endif /* GFX_VIEWPORT_H_ */
