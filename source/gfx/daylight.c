/*
 * daylight.c - The day and night cycle tables (see daylight.h).
 */
#include "daylight.h"


/*
 * What each phase does. `radius` is added to every light, `tint` is the code
 * screen_overlay() is given. Java (Delux GameState.render):
 *
 *     case 3: renderLight(..., 5); overlay(..., 1);
 *     case 4: renderLight(..., 2); overlay(..., 2);
 *     ...
 *     case 9: renderLight(..., 5); overlay(..., -1);
 *
 * The full day (0 to 2) has no entry in the Java switch, so it has none here
 * either: it never gets past daylight_is_dark().
 *
 * Delux has ten phases; this port adds an eleventh, the dead of night, between
 * its phases 6 and 7. It is the darkest of all (code -5), so Delux's 7, 8 and 9
 * are 8, 9 and 10 here.
 */
typedef struct {
    int radius;
    int tint;
} DaylightPhase;

PRIVATE const DaylightPhase daylight_phases[DAYLIGHT_PHASES] = {
    /* 0 */ {0,  0},
    /* 1 */ {0,  0},
    /* 2 */ {0,  0},
    /* 3 */ {5,  1},
    /* 4 */ {2,  2},
    /* 5 */ {1,  3},
    /* 6 */ {0, -4},
    /* 7 */ {0, -5},
    /* 8 */ {1, -3},
    /* 9 */ {2, -2},
    /* 10 */ {5, -1}
};

/*
 * The most each channel is darkened by, per tint code: red, green and blue.
 * Java (Delux Screen.overlay): Color.createShadowCol(pixel, min(i, r), min(i, g), min(i, b))
 * with `i` the darkness of the pixel, one cap per case of its switch.
 *
 *     codes 1 to 3   dusk: green and blue go first, so the world turns orange
 *     code -5        the dead of night (not in Delux): one more shade off red and
 *                    green than the others, so almost nothing is left of the colour
 *     code -4        the night falls: the same on all three, so it turns grey
 *     codes -3 to -1 blue is spared more than red and green, which is moonlight
 */
PRIVATE const unsigned char daylight_tintCaps[9][3] = {
    /* -5 */ {4, 4, 3},
    /* -4 */ {3, 3, 3},
    /* -3 */ {3, 3, 1},
    /* -2 */ {2, 2, 0},
    /* -1 */ {1, 1, 0},
    /*  0 */ {0, 0, 0},
    /*  1 */ {0, 1, 1},
    /*  2 */ {0, 2, 2},
    /*  3 */ {1, 3, 3}
};

/* How the stairs' glow is held back, per phase. Java: StairsTile.getLightIntensReduce() */
PRIVATE const unsigned char daylight_stairsReduce[DAYLIGHT_PHASES] = {
    0, 0, 0, 51, 102, 153, 204, 255, 153, 102, 51
};


PUBLIC int daylight_phase(unsigned long ticks) {
    return (int) (ticks % DAYLIGHT_CYCLE_TICKS / DAYLIGHT_PHASE_TICKS);
}


PUBLIC boolean daylight_is_dark(int phase) {
    return phase >= DAYLIGHT_FIRST_DARK && phase < DAYLIGHT_PHASES;
}


PUBLIC int daylight_extra_radius(int phase) {
    if (phase < 0 || phase >= DAYLIGHT_PHASES) return 0;

    return daylight_phases[phase].radius;
}


PUBLIC int daylight_overlay(int phase) {
    if (phase < 0 || phase >= DAYLIGHT_PHASES) return 0;

    return daylight_phases[phase].tint;
}


PUBLIC int daylight_stairs_reduce(int phase) {
    if (phase < 0 || phase >= DAYLIGHT_PHASES) return 0;

    return daylight_stairsReduce[phase];
}


PUBLIC int daylight_tint_cap(int code, int channel) {
    if (code < -5 || code > 3 || channel < 0 || channel > 2) return 0;

    return daylight_tintCaps[code + 5][channel];
}


/* A channel's multiplier for a cap: a cap of c leaves (5 - c) of the 5 shades above black. */
PRIVATE int daylight_multiplier(int cap) {
    return (5 - cap) * 255 / 5;
}


PUBLIC void daylight_ambient(unsigned long ticks, int* r, int* g, int* b) {
    /*
     * Position in the cycle in ticks, measured from the middle of phase 0: the
     * values of a phase are the ones at its middle, and the world blends from
     * there to the next phase's.
     */
    unsigned long inCycle = ticks % DAYLIGHT_CYCLE_TICKS;
    unsigned long shifted = (inCycle + DAYLIGHT_CYCLE_TICKS - DAYLIGHT_PHASE_TICKS / 2) % DAYLIGHT_CYCLE_TICKS;

    int from = (int) (shifted / DAYLIGHT_PHASE_TICKS);
    int to   = (from + 1) % DAYLIGHT_PHASES;
    int t    = (int) (shifted % DAYLIGHT_PHASE_TICKS);   /* 0 .. DAYLIGHT_PHASE_TICKS - 1 */

    /*
     * A run starts at the first tick of a full day, and the flat game is at full
     * daylight from it. So the dawn that closes the cycle gets to full daylight
     * by the end of the cycle, in the half phase it has, and not by the middle of
     * phase 0: it is twice as fast, and from there the day holds.
     */
    if (from == DAYLIGHT_PHASES - 1) {
        t *= 2;
        if (t > DAYLIGHT_PHASE_TICKS) t = DAYLIGHT_PHASE_TICKS;
    }

    /* The middle of phase `from` is where `shifted` is a whole number of phases. */
    int channels[3];

    for (int c = 0; c < 3; ++c) {
        int a0 = daylight_multiplier(daylight_tint_cap(daylight_phases[from].tint, c));
        int a1 = daylight_multiplier(daylight_tint_cap(daylight_phases[to].tint, c));

        channels[c] = a0 + (a1 - a0) * t / DAYLIGHT_PHASE_TICKS;
    }

    *r = channels[0];
    *g = channels[1];
    *b = channels[2];
}
