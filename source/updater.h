/*
 * updater.h - One tick of the game, and the clock of the day
 *             (Java: Game.tick() of the original, in Minicraft Plus
 *             minicraft.core.Updater).
 *
 * The main loop calls updater_tick() sixty times a second. It polls the input and
 * ticks either the menu that is up or the level the player is on, and it runs the
 * state machines around them: the clock of the day, dying, winning, taking the
 * stairs.
 */
#ifndef UPDATER_H_
#define UPDATER_H_ 1

#include "utils/javalang.h"

/* Ticks since the program started, for the blink of the focus prompt. Java: `private int tickCount` */
extern unsigned long updater_tickCount;

/*
 * Ticks played this run: it counts while the player lives and has not won.
 * Java: `public int gameTime`
 */
extern int updater_gameTime;

/*
 * Ticks of the day and night cycle played this run: they only count while no menu
 * is open, so the clock stops with the game. Java: Updater.tickCount of Plus
 */
extern unsigned long updater_dayTicks;

/* The phase of the day those ticks are in, 0 to 10 (see gfx/daylight.h). Java: `public int dayTime` */
extern int updater_dayTime;

/*
 * One simulation step: advances the play time, polls input and either ticks the
 * active menu or the world; it also drives the death, win and level-transition
 * state machines, and lets the first-person camera advance on the same fixed
 * step. Java: Game.tick()
 */
PUBLIC void updater_tick(void);

#endif /* UPDATER_H_ */
