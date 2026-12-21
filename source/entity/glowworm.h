/*
 * glowworm.h - The Glowworm: a tiny light that wanders the trees at night
 *              (Java: com.mojang.ld22.entity.mob.Glowworm of Minicraft Delux).
 *
 * It lives only in the dark. Glowworms appear on the surface at dusk, always
 * on a tree, drift among the trees giving off a little light, and fade away
 * as the dawn comes. They cannot be hurt and nothing collides with them.
 */
#ifndef ENTITY_GLOWWORM_H_
#define ENTITY_GLOWWORM_H_ 1

#include "mob.h"

#include "../utils/javalang.h"

/*
 * The phases of the day (see daylight.h) the glowworms care about. Java: the
 * `dayTime` tests of Glowworm.tick() and GameState.tick(), here with the dead of
 * night in between, so Delux's 8 and 9 are the dawn phases 9 and 10.
 *
 * A whole swarm appears on the first spawn phase, then one more is tried every
 * tick until the last one. They thin out on the two dawn phases (the second one
 * faster) and are all gone when the day comes back.
 */
#define GLOWWORM_SPAWN_FIRST 4
#define GLOWWORM_SPAWN_LAST  6
#define GLOWWORM_FADE_EARLY  9
#define GLOWWORM_FADE_LATE   10

/*
 * The odds, per tick, that a glowworm on a tree goes out on each dawn phase: one
 * in so many. Java has 1000 and 200 over dawn phases of 3600 ticks; the dawn
 * phases of this port last 1500, so the odds are scaled to thin the glowworms
 * out just as much by the end of each (about 97% by the end of the first, and
 * all of them by the end of the second).
 */
#define GLOWWORM_FADE_EARLY_ODDS 400
#define GLOWWORM_FADE_LATE_ODDS  80

/* How many glowworms appear all at once when the first spawn phase begins. */
#define GLOWWORM_SWARM       100

typedef struct Glowworm Glowworm;

struct Glowworm {
    /* Inheritance: Mob, always the first member. */
    Mob mob;
    /* Direction it is heading in. Java: `protected int xa, ya` of Mob */
    int xa, ya;
    /* Ticks left drifting in the current direction. Java: randomWalkTime */
    int randomWalkTime;
    /* Ticks left resting on its tree. Java: waitTime */
    int waitTime;
};

/* Constructor. Java: Glowworm() */
PUBLIC void glowworm_create(Glowworm* this);

/* Java: Glowworm.tick() */
PUBLIC OVERRIDE void glowworm_tick(Glowworm* this);

/* Java: Glowworm.render(Screen) */
PUBLIC OVERRIDE void glowworm_render(Glowworm* this, Screen* screen);

/* Java: Glowworm.getLightRadius(): it flickers, 1 most of the time. */
PUBLIC OVERRIDE int glowworm_get_light_radius(Glowworm* this);

/* Java: Glowworm.getLightIntensReduce() */
PUBLIC OVERRIDE int glowworm_get_light_intens_reduce(Glowworm* this);

/* Java: Glowworm.findStartPos(Level): a tree with at most two glowworms near it. */
PUBLIC OVERRIDE boolean glowworm_find_start_pos(Glowworm* this, struct Level* level);

/* Java: Glowworm.blocks(Entity) { return false; } */
PUBLIC OVERRIDE boolean glowworm_blocks(Glowworm* this, Entity* other);

/* Java: Glowworm.doHurt(int, int) {}: nothing hurts it. */
PUBLIC OVERRIDE void glowworm_do_hurt(Glowworm* this, int damage, int attackDir);

/*
 * The spawning rule of the game clock (Java: GameState.tick, the dayTime
 * block): `oldPhase` and `phase` are the day's phase before and after this tick,
 * `level` is the surface.
 */
PUBLIC void glowworm_spawn_tick(struct Level* level, int oldPhase, int phase);

#endif /* ENTITY_GLOWWORM_H_ */
