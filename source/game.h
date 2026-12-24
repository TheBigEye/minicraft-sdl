/*
 * game.h - What the whole game shares, and its entry point
 *          (Java: com.mojang.ld22.Game, the part of it that Minicraft Plus
 *          keeps in minicraft.core.Game).
 *
 * Java's single Game class is the window, the loop, the world and the renderer
 * all at once. Following Minicraft Plus, the port cuts it in six, one file each,
 * and what stays here is what all of them need to see and nothing else:
 *
 *     game.[ch]           the player, the level stack, the menu that is up, the
 *                         flags of the run; main()
 *     initializer.[ch]    startup, the SDL window, the fixed-rate main loop
 *     updater.[ch]        one tick of the game and the clock of the day
 *     world.[ch]          making a world, moving between its levels
 *     renderer.[ch]       drawing a frame and putting it on the window
 *     crash_handler.[ch]  the report written when the game dies; invisible
 *                         until then
 *
 * main() is the conductor, as Game.main() is in Plus: it calls each of them in
 * turn and holds none of their logic.
 */
#ifndef GAME_H_
#define GAME_H_ 1

#include "utils/javalang.h"

#include "entity/player.h"
#include "level/level.h"
#include "screen/menu.h"

/* Levels in the stack: three caves, the surface and the sky. Java: `LEVEL_AMOUNT` */
#define GAME_LEVELS 5

/* Index of the surface in the stack, where the player starts and which the caves lie under. */
#define GAME_SURFACE 3

/* The single player entity. Java: `public Player player` */
extern Player* game_player;

/* Sky, surface and three depths, deepest first. Java: `private Level[] levels` */
extern Level game_levels[GAME_LEVELS];

/* The level the player is on, and its index in game_levels. Java: `private Level level`, `currentLevel` */
extern Level* game_level;
extern int game_currentLevel;

/* The menu that is up, null while playing. Java: `public Menu menu` */
extern Menu* game_menu;

/* The HUD, drawn and ticked under whatever menu is up. Java: the end of renderGui() */
extern Menu* game_hud;

/*
 * Set once "Start game" is chosen. C-only: the port keeps an empty world ticking
 * behind the title menu, and this says whether there is a real one.
 */
extern boolean game_isInGame;

/* Set once the air wizard is down. Java: `private boolean hasWon` */
extern boolean game_hasWon;

/* The window has input focus. Java: `hasFocus()` of the Canvas */
extern boolean game_hasFocus;

/* The main loop runs while this is true. Java: `private boolean running` */
extern boolean game_running;

/* Ends the main loop after the current pass. Java: Game.quit() in Plus */
PUBLIC void game_quit(void);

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
 * Either way the screen's init() hook runs, which is what setMenu() does in Java.
 */
PUBLIC void game_set_menu_id(MenuId menu);
PUBLIC void game_set_menu_obj(void* menu);

/*
 * The selection keeps an `int` branch as well as the `MenuId` one, so that a plain
 * integer still lands on game_set_menu_id(), as Java accepts any expression of
 * the enum's underlying type.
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
    #define game_set_menu(m)  _Generic((m),                 \
            MenuId: game_set_menu_id,                       \
            default: game_set_menu_obj)(m)
#else
    #define game_set_menu(m)  _Generic((m),                 \
            MenuId: game_set_menu_id,                       \
            int:     game_set_menu_id,                      \
            default: game_set_menu_obj)(m)
#endif /* __INTELLISENSE__ */

#endif /* GAME_H_ */
