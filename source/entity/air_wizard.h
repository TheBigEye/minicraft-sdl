/*
 * air_wizard.h - The Air Wizard, the boss of the game
 *               (Java: com.mojang.ld22.entity.AirWizard).
 *
 * A 2000-HP wizard roaming the sky island; defeating it wins the game. It
 * attacks by firing spark projectiles in patterns.
 */
#ifndef ENTITY_AIR_WIZARD_H_
#define ENTITY_AIR_WIZARD_H_ 1

#include "mob.h"

#include "../utils/javalang.h"

typedef struct AirWizard AirWizard;

struct AirWizard {
    Mob mob;               /* Inheritance: Mob, always the first member. */
    int xa, ya;            /* Current walking velocity. Java: `private int xa, ya` */
    int randomWalkTime;    /* Ticks until it picks a new random direction. Java: randomWalkTime */
    int attackDelay;       /* Countdown to the next attack cycle. Java: `private int attackDelay` */
    int attackTime;        /* Ticks left in the current cycle. Java: `private int attackTime` */
    int attackType;        /* Which spark pattern is being fired. Java: `private int attackType` */
};

/* Constructor. Java: AirWizard() */
PUBLIC void airwizard_create(AirWizard* this);

/* Java: AirWizard.tick() */
PUBLIC OVERRIDE void airwizard_tick(AirWizard* this);

/* Java: AirWizard.doHurt(int damage, int attackDir) */
PUBLIC OVERRIDE void airwizard_do_hurt(AirWizard* this, int damage, int attackDir);

/* Java: AirWizard.render(Screen) */
PUBLIC OVERRIDE void airwizard_render(AirWizard* this, Screen* screen);

/* Java: AirWizard.touchedBy(Entity) */
PUBLIC OVERRIDE void airwizard_touched_by(AirWizard* this, Entity* entity);

/* Java: AirWizard.die() */
PUBLIC OVERRIDE void airwizard_die(AirWizard* this);

#endif /* ENTITY_AIR_WIZARD_H_ */
