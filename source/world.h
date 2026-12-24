/*
 * world.h - Making a world and moving between its levels
 *           (Java: Game.resetGame(), changeLevel() and won() of the original, in
 *           Minicraft Plus minicraft.core.World).
 *
 * The levels, the player and the current level themselves are Game's (game.h);
 * this is what is done to them: generating the stack, putting the player on its
 * surface, taking the stairs, winning.
 */
#ifndef WORLD_H_
#define WORLD_H_ 1

#include "utils/javalang.h"

#include "level/level.h"

/* Ticks since the player was removed, until the death menu shows. Java: `private int playerDeadTime` */
extern int world_playerDeadTime;

/* Depth change requested by the stairs, 0 for none. Java: `private int pendingLevelChange` */
extern int world_pendingLevelChange;

/* Ticks left before the won menu shows. Java: `private int wonTimer` */
extern int world_wonTimer;

/*
 * Frees the levels and the player and, when in game, regenerates the whole
 * five-level stack (sky down to depth 3), puts the player on the surface and
 * populates every level with mobs; the day starts again at its first tick.
 * Not in game, it only resets what the title menu shows. Java: Game.resetGame()
 */
PUBLIC void world_reset_game(void);

/* Releases the levels and the player. Java: the garbage collector */
PUBLIC void world_free(void);

/*
 * The level stack, by index (0 is the deepest cave, 4 the cloud level). C-only and
 * read-only: the 3D mode needs the cloud level over the surface and the surface
 * under the cloud level. Returns null for a slot that has not been generated yet.
 */
PUBLIC Level* world_get_level(int index);

/*
 * Moves the player between levels in the given direction: detaches the player,
 * moves to the level `dir` steps away and snaps the position to the tile grid
 * before adding it back. Java: Game.changeLevel(int)
 */
PUBLIC void world_change_level(int dir);

/* Asks for a level change at the end of this tick: the stairs do. Java: Game.scheduleLevelChange(int) in Plus */
PUBLIC void world_schedule_level_change(int dir);

/* Starts the win countdown after the air wizard dies. Java: Game.won() */
PUBLIC void world_won(void);

#ifdef GODMODE
/* Jump a whole level up (dir > 0) or down (dir < 0), clamped at the ends of
 * the stack. Returns false when it could not move. */
PUBLIC boolean world_debug_jump_level(int dir);
#endif

#endif /* WORLD_H_ */
