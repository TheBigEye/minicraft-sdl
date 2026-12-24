/*
 * world.c - Making a world and moving between its levels (see world.h).
 */
#include <string.h>

#include "world.h"

#include "debug_handler.h"
#include "game.h"
#include "gfx/3d/vignette.h"
#include "level/level.h"
#include "updater.h"
#include "sound/sound.h"


int world_playerDeadTime = 0;
int world_pendingLevelChange = 0;
int world_wonTimer = 0;


/*
 * Frees the levels that exist. `free` doubles as the liveness flag, so this test
 * is not defensive coding: the levels only exist once world_reset_game() has run
 * with game_isInGame set, and until then the array is all zeroes and calling through
 * a null `free` would crash.
 */
PRIVATE void world_free_levels(void) {
    for (int i = 0; i < GAME_LEVELS; ++i) {
        if (game_levels[i].free) {
            LOG_TRACE("freeing level %d", i);
            game_levels[i].free(game_levels + i);
        }
    }
}


PUBLIC void world_free(void) {
    world_free_levels();

    if (game_player) {
        game_player->mob.entity.free(&game_player->mob.entity);
        delete(game_player);
        game_player = null;
    }
}


PUBLIC Level* world_get_level(int index) {
    if (index < 0 || index >= GAME_LEVELS) return null;

    if (game_levels[index].tiles == null) return null;

    return game_levels + index;
}


PUBLIC void world_change_level(int dir) {
    game_level->remove(game_level, &game_player->mob.entity);

    game_currentLevel += dir;
    game_level = game_levels + game_currentLevel;

    game_player->mob.entity.x = (game_player->mob.entity.x >> 4) * 16 + 8;
    game_player->mob.entity.y = (game_player->mob.entity.y >> 4) * 16 + 8;

    game_level->add(game_level, &game_player->mob.entity);

    sound_play(SOUND_STAIRS);   /* Java: Sound.stairs.play() */
}


PUBLIC void world_schedule_level_change(int dir) {
    world_pendingLevelChange = dir;
}


/* Starts the three-second win countdown. */
PUBLIC void world_won(void) {
    world_wonTimer = 60 * 3;
    game_hasWon = true;
}


/*
 * -DGODMODE: jump straight to another level, no stairs and no transition
 * screen. dir > 0 goes up (toward the sky), dir < 0 goes down; the call is
 * clamped at both ends of the stack so a held key cannot walk off it.
 *
 * Returns true when the level actually changed, so the caller can tell a
 * real jump from a bump against the last floor.
 */
#ifdef GODMODE
    PUBLIC boolean world_debug_jump_level(int dir) {
        /* The stack is deepest-first: index 0 is depth -3, index 4 is the sky,
        * so going up means adding. world_change_level() takes the same signed
        * step, which keeps the two in agreement. */
        int next = game_currentLevel + (dir > 0 ? 1 : -1);

        if (next < 0 || next >= GAME_LEVELS) return false;
        if (game_levels[next].tiles == null) return false;

        world_change_level(next - game_currentLevel);
        return true;
    }
#endif /* GODMODE */


PUBLIC void world_reset_game(void) {
    vignette_reset();
    if (game_hud) {
        game_hud->init(game_hud);
    }
    world_playerDeadTime = 0;
    world_wonTimer = 0;
    updater_gameTime = 0;
    game_hasWon = false;

    world_free_levels();

    if (!game_isInGame) {
        return;
    }

    /* Every level is built after this, so `free` is null exactly when the level is gone. */
    memset(game_levels, 0, sizeof(game_levels));

    game_currentLevel = GAME_SURFACE;

    /* Every run starts at the first tick of a full day. */
    updater_dayTicks = 0;
    updater_dayTime = 0;

    level_create(game_levels + 4, 128, 128, 1, 0);
    level_create(game_levels + 3, 128, 128, 0, game_levels + 4);
    level_create(game_levels + 2, 128, 128, -1, game_levels + 3);
    level_create(game_levels + 1, 128, 128, -2, game_levels + 2);
    level_create(game_levels + 0, 128, 128, -3, game_levels + 1);

    if (game_player) {
        game_player->mob.entity.free(&game_player->mob.entity);
        delete(game_player);
    }

    game_level = game_levels + game_currentLevel;
    game_player = new(Player);
    player_create(game_player);
    player_find_start_pos(game_player, game_level);

    game_level->add(game_level, &game_player->mob.entity);

    for (int i = 0; i < GAME_LEVELS; ++i) {
        game_levels[i].try_spawn(game_levels + i, 5000);
    }

    /* TODO: the saving system. A saved game would be restored here instead of generated. */
}
