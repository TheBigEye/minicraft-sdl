/*
 * daylight.h - The day and night cycle
 *              (Java: the dayTime logic of Minicraft Delux's GameState,
 *              Level.renderLight() and StairsTile.getLightIntensReduce()).
 *
 * A full day lasts DAYLIGHT_CYCLE_TICKS game ticks (eleven minutes at 60 ticks a
 * second) and is cut into eleven phases of DAYLIGHT_PHASE_TICKS each, numbered 0 to 10:
 *
 *     0 1 2   full day, no overlay at all
 *     3 4 5   dusk, the world takes a warm orange tint that gets deeper
 *     6       the night falls
 *     7       the dead of night, the darkest phase of all
 *     8 9 10  the night loosens its grip, to dawn
 *
 * Each dark phase says two things: how much wider every light shines (lights
 * are drawn bigger at dusk and dawn, so that the world does not go out in one
 * step) and which tint the dark gets. The tint is a code for screen_overlay(),
 * which owns what each code means.
 *
 * The tables are here, apart from Game and Screen, because the flat game and the
 * first-person view both read them: the same clock has to drive both.
 */
#ifndef GFX_DAYLIGHT_H_
#define GFX_DAYLIGHT_H_ 1

#include "../utils/javalang.h"

/* Ticks in one phase and in the whole cycle. Java: `tickCount % 36000 / 3600` */
#define DAYLIGHT_PHASE_TICKS 3600
#define DAYLIGHT_PHASES      11
#define DAYLIGHT_CYCLE_TICKS (DAYLIGHT_PHASES * DAYLIGHT_PHASE_TICKS)

/* First phase with an overlay, and the darkest one. */
#define DAYLIGHT_FIRST_DARK  3
#define DAYLIGHT_MIDNIGHT    7

/* The phase (0..10) that `ticks` ticks of play fall in. */
PUBLIC int daylight_phase(unsigned long ticks);

/* Whether the phase has an overlay: everything but the full day. */
PUBLIC boolean daylight_is_dark(int phase);

/* Extra radius, in light units of 8 pixels, that every light gets in the phase. */
PUBLIC int daylight_extra_radius(int phase);

/* The tint code to pass to screen_overlay() for the phase. */
PUBLIC int daylight_overlay(int phase);

/*
 * How much the glow of the stairs that lead up to the surface is held back in
 * the phase, 0 (full) to 255 (nothing): by day the stairs show daylight, at
 * midnight they are almost black. Java: StairsTile.getLightIntensReduce()
 */
PUBLIC int daylight_stairs_reduce(int phase);

/*
 * How far a tint code lets screen_overlay() darken one colour channel
 * (0 = red, 1 = green, 2 = blue), in steps of the palette's six shades per
 * channel: 0 leaves the channel alone, 3 takes up to three shades off it. A
 * code that is not a tint (the caves' 0 included) has no cap: every channel 0.
 */
PUBLIC int daylight_tint_cap(int code, int channel);

/*
 * The colour of the light of the world at `ticks` ticks of play, as one
 * multiplier per channel (0..255, 255 = untouched), for the first-person view,
 * which has no overlay to apply but a sky, a fog and a floor to colour.
 *
 * It is the same tint the flat game gets, taken from the same caps (a cap of
 * 3 is 2/5 of the channel left), but the flat game steps from one phase to the
 * next and this blends from the middle of a phase to the middle of the next
 * one, because a first-person sky that jumps once a minute looks like a bug.
 * The one exception is the end of the cycle: the dawn finishes at tick 0, so a
 * new run begins in full daylight, the same as the flat game.
 */
PUBLIC void daylight_ambient(unsigned long ticks, int* r, int* g, int* b);

#endif /* GFX_DAYLIGHT_H_ */
