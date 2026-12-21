/*
 * vignette.c - The "something is close" warning (see vignette.h).
 */
#include "vignette.h"

#include <math.h>

#include "../../entity/entity.h"
#include "../../game.h"
#include "../../renderer.h"
#include "../../utils/array_list.h"
#include "../screen.h"


/* How far away a hostile mob starts to show, and how near it is at full
 * strength, in world pixels (a tile is 16). Six tiles is a few strides of a
 * zombie: enough to turn round, not so far that the border is always on. */
#define VIGNETTE_FAR  96
#define VIGNETTE_NEAR 16

/* Strength gained and lost per tick (60 a second). Up in about a fifth of a
 * second, down in about a second and a half. */
#define VIGNETTE_RISE 14
#define VIGNETTE_FALL 3

/* The world area the vignette covers: the first-person picture, which is the
 * whole screen above the two-row HUD bar. */
#define VIGNETTE_VIEW_W WIDTH
#define VIGNETTE_VIEW_H (HEIGHT - 16)

/* Where the darkening starts, as a fraction of the way from the centre to a
 * corner: the middle of the picture is never touched. */
#define VIGNETTE_INNER 0.38

/* The most the corners are darkened at full strength, out of 255. Not all the
 * way: the world must stay readable even with a zombie on top of the player. */
#define VIGNETTE_MAX_ALPHA 214

/* How many brightness steps the fade is cut into. Six, like the levels of a
 * channel in the 2D palette, which is what gives it the chunky look of the
 * flat game's dithered darkness instead of a smooth gradient. */
#define VIGNETTE_STEPS 6

PUBLIC int vignette_strength = 0;

/* vignette_strength scaled to VIGNETTE_MAX_ALPHA, refreshed by the tick. */
PRIVATE int vignette_alphaScale = 0;

/* How far into the darkening each pixel of the world area is, 0..255. */
/* C-only: allocated on first use (about 50 KB), released by vignette_free(). */
PRIVATE byte* vignette_edge = null;


/* Fills vignette_edge on first use: a smooth oval from the centre outwards. */
PRIVATE void vignette_build_edge(void) {
    vignette_edge = new_array(byte, VIGNETTE_VIEW_W * VIGNETTE_VIEW_H);

    if (!vignette_edge) return;

    const double halfW = VIGNETTE_VIEW_W / 2.0;
    const double halfH = VIGNETTE_VIEW_H / 2.0;

    for (int y = 0; y < VIGNETTE_VIEW_H; ++y) {
        for (int x = 0; x < VIGNETTE_VIEW_W; ++x) {
            double nx = (x + 0.5 - halfW) / halfW;
            double ny = (y + 0.5 - halfH) / halfH;

            /* 0 in the middle, 1 in the corners. */
            double d = sqrt(nx * nx + ny * ny) / 1.41421356237;
            double t = (d - VIGNETTE_INNER) / (1.0 - VIGNETTE_INNER);

            if (t < 0.0) t = 0.0;
            if (t > 1.0) t = 1.0;

            vignette_edge[x + y * VIGNETTE_VIEW_W] = (byte) (t * t * (3.0 - 2.0 * t) * 255.0 + 0.5);
        }
    }

}


PUBLIC void vignette_free(void) {
    delete(vignette_edge);
}


/* The mobs that mean harm. The Air Wizard counts: it is the boss. */
PRIVATE boolean vignette_is_hostile(const Entity* e) {
    return e->type == ENTITY_ZOMBIE || e->type == ENTITY_SLIME || e->type == ENTITY_AIRWIZARD;
}


PUBLIC void vignette_reset(void) {
    vignette_strength = 0;
    vignette_alphaScale = 0;
}


PUBLIC void vignette_tick(Level* level, Player* player) {
    int target = 0;
    Entity* me = &player->mob.entity;

    if (!me->removed) {
        int nearestSq = VIGNETTE_FAR * VIGNETTE_FAR;
        boolean found = false;

        for_each(Entity*, e, level->entities) {

            if (e->removed || !vignette_is_hostile(e)) continue;

            int dx = e->x - me->x;
            int dy = e->y - me->y;
            int sq = dx * dx + dy * dy;

            if (sq < nearestSq) {
                nearestSq = sq;
                found = true;
            }
        }

        if (found) {
            /* 1 at VIGNETTE_NEAR and closer, 0 at VIGNETTE_FAR, eased so the
             * border does not appear as a sudden ring. */
            double t = (VIGNETTE_FAR - sqrt((double) nearestSq)) / (VIGNETTE_FAR - VIGNETTE_NEAR);

            if (t > 1.0) t = 1.0;
            if (t < 0.0) t = 0.0;

            target = (int) (t * t * (3.0 - 2.0 * t) * 255.0 + 0.5);
        }
    }

    if (target > vignette_strength) {
        vignette_strength = math_min(vignette_strength + VIGNETTE_RISE, target);
    } else {
        /* A dead player's menu opens after a second: clear the border by then. */
        int fall = me->removed ? VIGNETTE_FALL * 3 : VIGNETTE_FALL;

        vignette_strength = math_max(vignette_strength - fall, target);
    }

    vignette_alphaScale = vignette_strength * VIGNETTE_MAX_ALPHA / 255;
}


PUBLIC uint32_t vignette_apply_rgb(uint32_t rgb, int x, int y) {
    if (vignette_alphaScale <= 0) return rgb;
    if (x < 0 || y < 0 || x >= VIGNETTE_VIEW_W || y >= VIGNETTE_VIEW_H) return rgb;
    if (!vignette_edge) vignette_build_edge();
    if (!vignette_edge) return rgb;

    int edge = vignette_edge[x + y * VIGNETTE_VIEW_W];

    if (edge == 0) return rgb;

    int a = edge * vignette_alphaScale / 255;

    /* a is 0..255 of darkness; in steps that is a * STEPS / 255, say 2.4. The
     * ordered threshold of this pixel (0..15 out of 16, in 255ths) is added
     * before the cut, so a 2.4 becomes a 3 on some pixels and a 2 on the
     * rest in a fixed pattern: the stipple. A pixel with no darkness at all
     * never gets a step (the threshold is always under 255), and the last
     * step is left out so even the corners keep a sixth of their light. */
    int threshold = (screen_dither[(x & 3) + (y & 3) * 4] * 255 + 127) / 16;
    int step = math_min((a * VIGNETTE_STEPS + threshold) / 255, VIGNETTE_STEPS - 1);

    if (step == 0) return rgb;

    int keep = VIGNETTE_STEPS - step;
    int r = (int) ((rgb >> 16) & 255u) * keep / VIGNETTE_STEPS;
    int g = (int) ((rgb >> 8) & 255u) * keep / VIGNETTE_STEPS;
    int b = (int) (rgb & 255u) * keep / VIGNETTE_STEPS;

    return ((uint32_t) r << 16) | ((uint32_t) g << 8) | (uint32_t) b;
}
