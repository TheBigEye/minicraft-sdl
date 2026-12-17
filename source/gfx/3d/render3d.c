/*
 * render3d.c - The 3D mode's whole public surface
 *              (C-only; see render3d.h for the contract with the game).
 *
 * This file is the only one under gfx/3d that knows the game exists as a
 * whole. It reads the level and the player from game.c's published globals,
 * turns the camera into whatever the simulation needs to see, and hands the
 * frame to view3d.c. Nothing here writes to a Level, an Entity or a Tile.
 *
 * It does not talk to SDL at all. Every key it reads is one of the game's own
 * Key objects, filled by input_handler.c from the event loop - the same Key
 * objects the flat game plays with. That is not a stylistic choice: SDL 1.2,
 * SDL2 and SDL3 disagree about how to ask whether a key is down (the return
 * type changed, SDL3 added an argument to the scancode lookup), and the whole
 * point of input_handler.c is that exactly one file in the tree knows those
 * differences. Reading the Key objects keeps that promise and compiles
 * unchanged against all three.
 *
 * The controls are the spec's: A and D rotate the camera, W and S walk
 * forward and back, and there is no strafing and no mouse. The camera owns
 * its own yaw; the simulation only ever learns which of its four cardinal
 * directions that yaw is closest to.
 *
 * Walking is the interesting part. The mode does not call mob_move() itself:
 * it presses the game's own movement keys in the direction the camera faces
 * and lets the 2D player logic do the walking. That is what keeps collision,
 * stamina, swimming, knockback, furniture and the stairs exactly as they are
 * in the flat game, with no second implementation to drift out of sync.
 */
#include "render3d.h"

#include <math.h>

#include "../../entity/player.h"
#include "../../game.h"
#include "../../input_handler.h"
#include "../../item/item.h"
#include "../../level/tile/tile.h"
#include "../../log.h"
#include "../../utils/utils.h"
#include "texture3d.h"
#include "view3d.h"
#include "camera.h"
#include "world3d.h"

/* The mode's state, all of it private to this file. */
typedef struct Render3D {
    /* True while the mode draws. */
    boolean active;
    /* True once the objects are allocated. */
    boolean ready;

    /* F7, edge-detected: held down as of the last frame. */
    boolean toggleWasDown;

    /* Where the player was standing last frame, to notice a level change. */
    Level* level;
} Render3D;

PRIVATE Render3D render3d;


/*
 * F7, edge-detected.
 *
 * The key is not one the game tracks, because no menu needs it, so it is read
 * where every other key is read: input_handler.c feeds this Key from the
 * event loop, and the mode only has to notice the moment it goes down.
 */
PUBLIC boolean render3d_toggle_down(void) {
    return input_toggleKey.down;
}


PUBLIC boolean render3d_active(void) {
    return render3d.active && render3d.ready;
}


PUBLIC void render3d_set(boolean on) {
    /* Java: the static constructor. Idempotent; methods install once. */
    STATIC boolean created = false;

    if (!created) {
        view3d_create();
        created = true;
    }

    if (on == render3d.active) return;

    render3d.active = on;

    if (on) {
        if (!render3d.ready) {
            view3d_init();
            render3d.ready = true;
        }

        view3d_set_enabled(true);

        /* Face the way the player already faces, so switching on is not a
         * disorientation. */
        if (game_player) {
            view3d_reset_camera(game_player, true);
            render3d.level = game_player->mob.entity.level;
        }

        /*
         * Tell the input layer first: from now on the movement keys turn
         * and walk the camera, and the flat game must not walk the player
         * with them at the same time.
         */
        input_set_first_person(true);

        LOG_INFO("3D view on");
    } else {
        if (render3d.ready) {
            view3d_set_enabled(false);
        }

        input_set_first_person(false);

        LOG_INFO("3D view off");
    }
}


PUBLIC int render3d_view_width(void) {
    return VIEW3D_W;
}


PUBLIC int render3d_view_height(void) {
    return VIEW3D_H;
}


/*
 * One game tick of the mode, called from the same fixed 60 Hz loop as the
 * rest of the simulation.
 *
 * This is where the camera advances and where the player walks, and it is
 * deliberately NOT in render3d_frame(): a renderer runs once per frame, and
 * a frame has no fixed length, so anything time-dependent that lives there
 * ends up running at the speed of the machine. Turning used to be exactly
 * that - fast on a fast machine, slow on a slow one, and jittery when the
 * frame rate wobbled - which is what made the controls feel wrong.
 */
PUBLIC void render3d_tick(void) {
    if (!render3d.active || !render3d.ready || !game_player) return;

    /*
     * A menu pauses the world, and that has to include this controller.
     *
     * game_tick() stops ticking the level while a menu is up, so nothing
     * else moves - but this function is called from the main loop, outside
     * game_tick(), and used to walk the player regardless. Holding a key
     * with a crafting table open therefore slid the player around behind
     * the menu while the menu itself received no input at all, because in
     * this mode the arrows go to the walk keys and not to the keys the
     * menus read.
     *
     * Both halves are fixed: input_set_menu_open() reroutes the arrows to
     * the menu keys, and this early return stops the controller. Turning is
     * left out too - the view should sit still while the player is reading
     * a menu, exactly as the flat game does.
     */
    if (input_menu_open()) return;

    view3d_player_tick(game_player);
}


/*
 * The swing the crosshair asked for.
 *
 * Player.attack() picks its tile with the flat game's probe: twelve pixels
 * along one axis from the player's position. That is right in two dimensions
 * and wrong in this mode twice over - the camera turns freely, so the tile
 * under the crosshair can be the one across the corner, which no shift along
 * a single axis reaches; and the controller moves the player in sub-pixel
 * steps, so twelve pixels often never leaves the player's own tile. Trees,
 * cacti and ores are the ones that show it, because they are billboards hung
 * in the middle of their tile rather than rock columns you bump into.
 *
 * view3d_aim_tile() answers with the tile the crosshair is really on. When
 * that tile is one the flat probe could not have produced, this takes the
 * swing: it does the tile half of Player.attack() at that tile - the same
 * item hook, the same interact hook, the same hurt, the same stamina - and
 * clears the click, so the flat path cannot also swing at the wrong tile in
 * the same tick.
 *
 * When the probe agrees, or when the crosshair is on nothing solid, none of
 * this runs: the flat game swings exactly as it always did, entity boxes and
 * all. That is deliberate. A mob in front of the player has to keep being hit
 * the way it was, and the aim ray deliberately names no tile for it.
 *
 * This lives here, and not in player.c, because the flat game is a faithful
 * port of Java's Player and the aiming is a C-only extension: player.c does
 * not know this mode exists. The cost is that the tile half of attack() is
 * spelled twice; if the Java side ever changes, both spellings move.
 */
PUBLIC boolean render3d_aimed_swing(void) {
    if (!render3d_active() || !game_player) return false;
    if (!input_attack.clicked) return false;

    Player* player = game_player;
    Level* level = player->mob.entity.level;

    if (!level) return false;

    int xt, yt;

    if (!view3d_aim_tile(level, player, &xt, &yt)) return false;

    /*
     * Where the flat probe would have aimed. Written out rather than guessed
     * at: this is the test that decides who swings, so it has to be the same
     * arithmetic player_attack() uses, yo and r included.
     */
    {
        int yo = -2;
        int r = 12;
        int px = player->mob.entity.x >> 4;
        int py = (player->mob.entity.y + yo) >> 4;

        if (player->mob.dir == 0) py = (player->mob.entity.y + r + yo) >> 4;
        if (player->mob.dir == 1) py = (player->mob.entity.y - r + yo) >> 4;
        if (player->mob.dir == 2) px = (player->mob.entity.x - r) >> 4;
        if (player->mob.dir == 3) px = (player->mob.entity.x + r) >> 4;

        if (px == xt && py == yt) return false;
    }

    /* Vanilla's rule: a winded player swings and nothing happens. */
    if (player->stamina == 0) return false;

    --player->stamina;
    player->staminaRecharge = 0;

    player->attackDir = player->mob.dir;
    player->attackItem = player->activeItem;
    player->mob.walkDist += 8;

    Tile* tile = level->get_tile(level, xt, yt);
    boolean done = false;

    if (player->activeItem) {
        player->attackTime = 10;

        if (item_interact_on(player->activeItem, tile->id, level, xt, yt, player, player->attackDir)) {
            done = true;
        } else if (tile->interact(tile, level, xt, yt, player, player->activeItem, player->attackDir)) {
            done = true;
        }

        /* A tool that broke on that tile has to go, references first: the
         * swing animation keeps drawing attackItem while attackTime counts
         * down, and delete() clears its own argument. */
        if (item_is_depleted(player->activeItem)) {
            Item* spent = player->activeItem;

            if (player->attackItem == spent) player->attackItem = null;

            player->activeItem = null;

            item_free(spent);
            delete(spent);
        }
    }

    if (!done && (!player->activeItem || item_can_attack(player->activeItem))) {
        player->attackTime = 5;

        tile->hurt(tile, level, xt, yt, (Mob*) player,
                   player->mob.entity.random.next_int(&player->mob.entity.random, 3) + 1,
                   player->attackDir);
    }

    input_attack.clicked = false;

    return true;
}


PUBLIC uint32_t render3d_rgb_at(int x, int y) {
    return view3d_rgb_at(x, y);
}


PUBLIC boolean render3d_frame(Screen* screen) {
    if (!screen) return false;

    boolean toggleDown = render3d_toggle_down();

    if (toggleDown && !render3d.toggleWasDown) {
        render3d_set(!render3d.active);
    }

    render3d.toggleWasDown = toggleDown;

    if (!render3d.active || !game_player) return false;

    if (!render3d.ready) {
        view3d_init();
        render3d.ready = true;

        view3d_set_enabled(true);
        view3d_reset_camera(game_player, true);
    }

    Level* level = game_player->mob.entity.level;

    if (!level) return false;

    /*
     * A level change (the stairs, a fall, a respawn) means the camera's
     * cached textures belong to another world. The mode notices it here
     * rather than asking game.c to tell it.
     */
    if (level != render3d.level) {
        render3d.level = level;
        view3d_reset_camera(game_player, true);
    }

    view3d_render(level, game_player, false);

    return true;
}


/*
 * Releases everything the mode owns, at shutdown.
 *
 * The camera's buffers, the scratch screen the sprites are drawn on and the
 * texture cache all live in the three modules below; this is the one place
 * that knows they exist at once. Before this existed, a session that had
 * touched F7 once left all of them allocated.
 */
PUBLIC void render3d_free(void) {
    render3d.active = false;
    render3d.ready = false;

    view3d_free();
    tex3d_art_free();
}
