/*
 * game.h - The game globals
 *          (Java: com.mojang.ld22.Game): window geometry, the player, run
 *          state and the level-change plumbing shared by every screen.
 */
#ifndef GAME_H_
#define GAME_H_ 1

#include "utils/javalang.h"

#include "entity/player.h"
#include "level/level.h"
#include "gfx/sprite_sheet.h"
#include "screen/menu.h"

#define HEIGHT 192  /* Internal screen height in pixels. */
#define WIDTH 288   /* Internal screen width in pixels. */
#if defined(__DJGPP__) && defined(USE_SDL3)
#define SCALE 2     /* Fit the DOS software surface inside 640x480 VBE. */
#else
#define SCALE 3     /* Window scale factor per internal pixel. */
#endif

/* The single player entity. Java: `public Player player` */
extern Player* game_player;
/* Ticks played this run. Java: `public int gameTime` */
extern int game_gameTime;
/*
 * Ticks of the day and night cycle played this run: they only count while no menu
 * is open, so the clock stops with the game. Java: `tickCount` of Minicraft
 * Delux's GameState
 */
extern unsigned long game_dayTicks;
/* The phase of the day those ticks are in, 0 to 10 (see daylight.h).
 * Java: `public int dayTime` of Minicraft Delux's GameState */
extern int game_dayTime;
/* Depth change requested by the stairs. Java: `private int pendingLevelChange` */
extern int game_pendingLevelChange;
/*
 * Set once "Start game" is chosen. C-only: the port keeps an empty world
 * ticking behind the title menu, and this says whether there is one.
 */
extern boolean game_isInGame;

/* Main framebuffer the world and the HUD draw into.
 * Java: `private Screen screen` */
extern Screen game_screen;
/* Light map overlaid on the caves, and above ground at night.
 * Java: `private Screen lightScreen` */
extern Screen game_lightScreen;

/* Frees and regenerates every level and the player. Java: Game.resetGame() */
PUBLIC void game_reset(void);

/*
 * The level stack, by index (0 is the deepest cave, 4 the cloud level). C-only
 * and read-only: the 3D mode needs the cloud level over the surface and the
 * surface under the cloud level, and those two are only reachable through game.c's
 * own array. Returns null for a slot that has not been generated yet.
 */
PUBLIC Level* game_levels_get(int index);

/*
 * Switches to a menu, the C counterpart of Java's Game.setMenu(Menu).
 *
 * Two overloads, dispatched on the argument type by _Generic (see the
 * "Overloading" note in javalang.h for why the branches hold the function name):
 *
 *   game_set_menu(MENU_TITLE);      by id, the form used all over the port
 *   game_set_menu(&titlemenu);     by object, as Java passes a reference;
 *                                  Menu is the first member of every
 *                                  screen, so any of them works
 *   game_set_menu(null);           closes the menus, back to gameplay
 *
 * Either way the screen's init() hook runs, which is what setMenu() does in
 * Java.
 */
PUBLIC void game_set_menu_id(MenuId menu);
PUBLIC void game_set_menu_obj(void* menu);

/*
 * The selection keeps an `int` branch as well as the `MenuId` one, so that a plain
 * integer still lands on game_set_menu_id(), as Java accepts any expression of the
 * enum's underlying type.
 *
 * Neither GCC nor Clang complains (both are silent with -Wall -Wextra), but the
 * front-end behind Visual Studio Code's C/C++ extension treats the enum and int as
 * the same type and reports a bogus
 *     duplicate association type ("int") in _Generic selection
 * on every translation unit that includes this header. That is a false positive,
 * and the extension has no per-message filter: the only switch is the blunt
 * "C_Cpp.errorSquiggles": "Disabled", which also discards every other squiggle.
 *
 * So the redundant branch is hidden from that front-end only. It defines
 * __INTELLISENSE__, so real builds keep the int association while IntelliSense
 * sees a selection with no duplicate types. Call sites are unaffected: they pass a
 * MenuId constant, a menu object or null.
 */
#ifdef __INTELLISENSE__
    #define game_set_menu(m)  _Generic((m),         \
            MenuId: game_set_menu_id,              \
            default: game_set_menu_obj)(m)
#else
    #define game_set_menu(m)  _Generic((m),         \
            MenuId: game_set_menu_id,              \
            int:     game_set_menu_id,              \
            default: game_set_menu_obj)(m)
#endif /* __INTELLISENSE__ */

/* Starts the win countdown after the air wizard dies. Java: Game.won() */
PUBLIC void game_won(void);

/* Moves the player between levels in the given direction.
 * Java: Game.changeLevel(int) */
PUBLIC void game_change_level(int dir);

#ifdef GODMODE
/* Jump a whole level up (dir > 0) or down (dir < 0), clamped at the ends of
 * the stack. Returns false when it could not move. */
PUBLIC boolean game_debug_jump_level(int dir);
#endif


#endif /* GAME_H_ */
