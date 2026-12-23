/*
 * game.c - What the whole game shares, and its entry point (see game.h).
 */
#include <string.h>

#include "game.h"

#include "crafting/crafting.h"
#include "crash_handler.h"
#include "gfx/3d/render3d.h"
#include "initializer.h"
#include "input_handler.h"
#include "renderer.h"
#include "screen/status_menu.h"
#include "sound/sound.h"
#include "world.h"

#if defined(__DJGPP__) && defined(USE_SDL3)
/* The DOS SDL_RunApp wrapper enables DPMI near pointers for VGA/VESA. It goes in the file that has main(). */
#include <SDL3/SDL_main.h>
#endif


Player* game_player = null;
Level game_levels[GAME_LEVELS] = {0};
Level* game_level = null;
int game_currentLevel = GAME_SURFACE;
Menu* game_menu = null;
Menu* game_hud = null;
boolean game_isInGame = false;
boolean game_hasWon = false;
boolean game_hasFocus = false;
boolean game_running = true;


PUBLIC void game_quit(void) {
    game_running = false;
}


/*
 * Java: Game.setMenu(Menu). Runs the incoming screen's init hook.
 *
 * The two overloads differ only in how they name the screen: by id, or by
 * the object itself. `game_set_menu()` in game.h picks one from the
 * argument's type.
 */
PUBLIC void game_set_menu_id(MenuId menu) {
    game_menu = menu_get(menu);

    if (game_menu) {
        game_menu->init(game_menu);
    }

    /*
     * The input layer has to know a menu is up: in the first-person view the
     * arrows otherwise keep driving the camera and the player, and the menu
     * gets nothing. See input_set_menu_open().
     */
    input_set_menu_open(game_menu != null);
}


/*
 * `menu` is a Menu*, or a pointer to any screen, since Menu is the first
 * member of all of them. null closes the menus and resumes gameplay.
 */
PUBLIC void game_set_menu_obj(void* menu) {
    game_menu = (Menu*) menu;

    if (game_menu) {
        game_menu->init(game_menu);
    }

    input_set_menu_open(game_menu != null);
}


/*
 * Gives back what the run took, whatever point of the startup it got to: the
 * pieces that were never made are still null or zero, and every free below
 * checks for that.
 */
PRIVATE void game_shutdown(void) {
    renderer_free();
    statusmenu_free(&statusmenu);

    sound_quit();
    initializer_quit();
    crafting_free();

    /* The 3D mode's buffers and texture cache, if it was ever switched on. */
    render3d_free();

    world_free();
}


/*
 * Java: Game.main(String[]).
 *
 * The order is the one Minicraft Plus uses: the crash report first so that nothing
 * after it can die unseen, then the data the game is made of, the screens, a world to
 * stand behind the title menu, the window, and the loop.
 */
PUBLIC int main(int argc, char** argv) {
    int ret = 0;

    (void) argc;
    (void) argv;

    crash_handler_install();

    initializer_init();
    game_hud = menu_get(MENU_STATUS);

    if (!renderer_init_screen()) {
        ret = 1;
    } else {
        world_reset_game();
        game_set_menu(MENU_TITLE);

        if (!initializer_init_video()) {
            ret = 1;
        } else {
            /* Audio (embedded WAVs plus a software mixer). Never fatal: with no device the game is silent. */
            sound_init();

            ret = initializer_create_window() ? initializer_run() : 1;
        }
    }

    game_shutdown();

    return ret;
}
