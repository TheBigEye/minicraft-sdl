/*
 * updater.c - One tick of the game, and the clock of the day (see updater.h).
 */
#include "updater.h"

#include "entity/glowworm.h"
#include "game.h"
#include "gfx/3d/render3d.h"
#include "gfx/3d/vignette.h"
#include "gfx/daylight.h"
#include "input_handler.h"
#include "level/level.h"
#include "level/tile/tile.h"
#include "world.h"


unsigned long updater_tickCount = 0;
int updater_gameTime = 0;
unsigned long updater_dayTicks = 0;
int updater_dayTime = 0;


/*
 * What happens in a tick when no menu is up: the day goes on, the player dies or
 * wins or takes the stairs, and the level ticks.
 */
PRIVATE void updater_tick_world(void) {
    /* The day goes on while the game does, and only then. */
    int oldDayTime = updater_dayTime;

    ++updater_dayTicks;
    updater_dayTime = daylight_phase(updater_dayTicks);

    /* Dusk brings the glowworms out on the surface, wherever the player is. */
    glowworm_spawn_tick(game_levels + GAME_SURFACE, oldDayTime, updater_dayTime);

    if (game_player->mob.entity.removed) {
        ++world_playerDeadTime;

        if (world_playerDeadTime > 60) {
            game_set_menu(MENU_DEAD);
        }
    } else {
        if (world_pendingLevelChange != 0) {
            game_set_menu(MENU_LEVEL_TRANSITION);
            world_pendingLevelChange = 0;
        }
    }

    if (world_wonTimer > 0) {
        if (--world_wonTimer == 0) {
            game_set_menu(MENU_WON);
        }
    }

    /*
     * The first-person mode aims with a free yaw, and the flat
     * game's twelve-pixel probe cannot name every tile the crosshair
     * can be on. The mode takes those swings itself, here, before the
     * level ticks, because the player's own swing runs inside that
     * tick and this is what stops both from happening.
     */
    render3d_aimed_swing();

    game_level->tick(game_level);
    ++tile_tickCount;

    /* Border warning of the 3D view when a hostile mob is close. It only
     * reads the level; it is frozen with the world while a menu is open. */
    if (game_isInGame) {
        vignette_tick(game_level, game_player);
    }
}


/* A tick of the game proper: the play time, the input, and the menu or the world. */
PRIVATE void updater_tick_game(void) {
    if (game_isInGame) {
        if (!game_player->mob.entity.removed && !game_hasWon) {
            ++updater_gameTime;
        }
    }

    input_tick();

    if (game_menu) {
        game_menu->tick(game_menu);
    } else {
        updater_tick_world();
    }

    /* After the menu or the world, either of which may have changed the hand. */
    if (game_hud) {
        game_hud->tick(game_hud);
    }
}


PUBLIC void updater_tick(void) {
    ++updater_tickCount;

    if (!game_hasFocus) {
        input_release_all();
    } else {
        updater_tick_game();
    }

    /*
     * The first-person camera and walk advance here, on the
     * fixed sixty-a-second step, so that turning and walking
     * take the same time on every machine. Doing it in the
     * renderer would tie them to the frame rate.
     */
    render3d_tick();
}
