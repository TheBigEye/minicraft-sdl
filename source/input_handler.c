/*
 * input_handler.c - Translates SDL key events into the six game actions
 *                  (Java: com.mojang.ld22.InputHandler).
 *
 * The keymap keeps the original's quirks (the "6" key for moving right, for
 * instance) and offers several aliases per action, as the Java original did
 * for arrows and letters.
 */
#include "input_handler.h"

#include "log.h"


Key input_up;
Key input_down;
Key input_left;
Key input_right;
Key input_attack;
Key input_menu;

/* The physical split the 3D mode reads; see input_handler.h. */
Key input_turnLeft;
Key input_turnRight;
Key input_walkForward;
Key input_walkBack;

/* -DGODMODE level-jump modifier; see input_handler.h. */
Key input_shiftKey;

/*
 * Which of the two meanings the movement keys have.
 *
 * Nearly every movement physical key carries two meanings: W is "walk
 * north" in the flat game and "walk forward" in the first-person view, A is
 * "walk west" and "turn left". Both meanings are registered, and this flag
 * says which one is live, so that only one system ever moves the player.
 *
 * It is a flag here rather than a test inside each reader because this is
 * the layer that knows about physical keys; the game and the renderer only
 * see the intents they care about.
 */
PRIVATE boolean firstPerson = false;
Key input_toggleKey;

/*
 * Whether a menu is up, in which case the movement keys mean "move the
 * selection" and nothing may walk the player.
 *
 * In the flat game this flag did not need to exist: the arrows were always
 * routed to `up`/`down`/`left`/`right`, those are the keys the menus read,
 * and a menu being open simply stopped Player.tick() from running. The
 * first-person mode broke that in a way nobody noticed until a crafting
 * table was used from the 3D view: the arrows are routed to walk_* and
 * turn_*, which no menu reads, so up and down did nothing in every menu -
 * and the walk that was supposed to be idle kept running, so holding the
 * key moved the player around behind the open menu instead.
 *
 * Two things have to be true while a menu is up: the keys must reach the
 * keys the menus read, and the first-person controller must not be allowed
 * to move anybody. This flag carries the first; render3d_tick() asks
 * input_menu_open() and does nothing for the second.
 */
PRIVATE boolean menuOpen = false;


/* Java: Key.toggle(boolean pressed). Registers a press or a release, and
 * counts the press for this tick. */
PUBLIC void key_toggle(Key* this, boolean pressed) {
    if (pressed != this->down) {
        this->down = pressed;
    }

    if (pressed) {
        ++this->presses;
    }
}


/*
 * Java: Key.tick().
 *
 * Consumes at most one pending press per tick: `clicked` stays true for
 * exactly one tick per press, which is what menus and item use check.
 */
PUBLIC void key_tick(Key* this) {
    if (this->absorbs < this->presses) {
        ++this->absorbs;
        this->clicked = true;
    } else {
        this->clicked = false;
    }
}


/*
 * Which set of keys the movement keys mean this tick.
 *
 * Three states, not two, because the first-person view is the only one that
 * takes the arrows away from the menus:
 *
 *   flat game, no menu   -> up/down/left/right   (menus agree, so it works)
 *   flat game, menu      -> up/down/left/right   (menus read these)
 *   first person, no menu-> walk and turn keys   (the controller reads these)
 *   first person, menu   -> up/down/left/right   (menus read these)
 *
 * So the walk meaning is live only when the first-person mode is on AND no
 * menu is up. Everything else is the flat meaning, which is also the menu
 * meaning. That single condition is what makes a crafting table usable from
 * the 3D view.
 */
PRIVATE boolean usingWalkKeys(void) {
    return firstPerson && !menuOpen;
}


/*
 * Tells the input layer a menu was opened or closed. Called from
 * game_set_menu(), which is the one place that knows.
 *
 * The press and absorb counters are cleared on the way in so the key that
 * opened the menu cannot also count as a click inside it - the same reason
 * input_set_first_person() releases everything.
 */
PUBLIC void input_set_menu_open(boolean open) {
    if (menuOpen == open) return;

    menuOpen = open;
    input_release_all();
}


PUBLIC boolean input_menu_open(void) {
    return menuOpen;
}


/* Java: InputHandler.tick(). Advances the press and consume state of all
 * six actions. */
/*
 * Tells the input layer which meaning movement keys have. Called by the 3D
 * mode when it is switched on and off.
 *
 * Releasing everything on the way in and out is deliberate: the key that is
 * held while the mode changes has one meaning on either side, and carrying
 * that press across would start the player walking the moment the view
 * appears, or keep them turning after it goes away.
 */
PUBLIC void input_set_first_person(boolean on) {
    if (firstPerson == on) return;

    input_release_all();
    firstPerson = on;
}


PUBLIC void input_tick(void) {
    key_tick(&input_up);
    key_tick(&input_down);
    key_tick(&input_left);
    key_tick(&input_right);
    key_tick(&input_attack);
    key_tick(&input_menu);
    key_tick(&input_turnLeft);
    key_tick(&input_turnRight);
    key_tick(&input_walkForward);
    key_tick(&input_walkBack);
    key_tick(&input_toggleKey);
}


/*
 * Drops the held state and any pending press of one key, so nothing fires
 * or keeps moving when focus comes back. Resetting presses and absorbs
 * together keeps presses - absorbs at zero without letting either counter
 * grow while the window sits in the background.
 */
PRIVATE void key_release(Key* this) {
    this->presses = 0;
    this->absorbs = 0;
    this->down = false;
    this->clicked = false;
}


/*
 * C-only: InputHandler.releaseAll(). Called on focus loss and on every
 * unfocused tick (some drivers can still queue key events without focus).
 */
PUBLIC void input_release_all(void) {
    key_release(&input_up);
    key_release(&input_turnLeft);
    key_release(&input_turnRight);
    key_release(&input_walkForward);
    key_release(&input_walkBack);
    key_release(&input_toggleKey);
    key_release(&input_down);
    key_release(&input_left);
    key_release(&input_right);
    key_release(&input_attack);
    key_release(&input_menu);
}


/*
 * Routes one SDL keysym to its action. Aliases per action:
 *
 *   move up    : W / up arrow
 *   move down  : S / down arrow
 *   move left  : A / left arrow
 *   move right : 6 / right arrow (original keymap quirk)
 *   menu       : Tab / Alt / Enter / X
 *   attack     : Space / Left Ctrl / Insert / C
 */
#ifdef USE_SDL1
PUBLIC void input_toggle(SDLKey key, boolean pressed) {
#else
PUBLIC void input_toggle(SDL_Keycode key, boolean pressed) {
#endif
    /*
     * SDL3 upper-cased the keycodes of the printable keys: SDLK_w became
     * SDLK_W and so on, because they now hold the Unicode code point rather
     * than the Latin-1 byte. The named keys (arrows, Tab, Insert...) kept
     * their spelling, so only the five letters below need the pair.
     */
    switch (key) {
        /*
         * The arrows and A/D. In the flat game these walk and strafe; in the
         * first-person view the vertical pair walks and the horizontal pair
         * turns. Only the live meaning is set. Handing both to their readers
         * is what used to make the player strafe while turning, and cancel
         * its own walk when W was held.
         */
        case SDLK_UP:
            if (usingWalkKeys()) key_toggle(&input_walkForward, pressed);
            else key_toggle(&input_up, pressed);
            break;
        case SDLK_DOWN:
            if (usingWalkKeys()) key_toggle(&input_walkBack, pressed);
            else key_toggle(&input_down, pressed);
            break;
        case SDLK_LEFT:
            key_toggle(usingWalkKeys() ? &input_turnLeft : &input_left, pressed);
            break;
        case SDLK_6:
        case SDLK_RIGHT:
            key_toggle(usingWalkKeys() ? &input_turnRight : &input_right, pressed);
            break;
        /*
         * A and D. In two dimensions these walk sideways, which is what the
         * original game used them for; in the first-person view they turn
         * the camera. Both meanings are registered here and each mode reads
         * the half it wants, so neither has to know about the other.
         */
#ifdef USE_SDL3
        case SDLK_A:
#else
        case SDLK_a:
#endif
            key_toggle(usingWalkKeys() ? &input_turnLeft : &input_left, pressed);
            break;
#ifdef USE_SDL3
        case SDLK_D:
#else
        case SDLK_d:
#endif
            key_toggle(usingWalkKeys() ? &input_turnRight : &input_right, pressed);
            break;
        /*
         * W and S. The vertical arrows already walk, so these are the same
         * action under the keys a first-person player reaches for.
         */
#ifdef USE_SDL3
        case SDLK_W:
#else
        case SDLK_w:
#endif
            if (usingWalkKeys()) key_toggle(&input_walkForward, pressed);
            else key_toggle(&input_up, pressed);
            break;
#ifdef USE_SDL3
        case SDLK_S:
#else
        case SDLK_s:
#endif
            if (usingWalkKeys()) key_toggle(&input_walkBack, pressed);
            else key_toggle(&input_down, pressed);
            break;
        case SDLK_F7:
            key_toggle(&input_toggleKey, pressed);
            break;
        case SDLK_LSHIFT:
        case SDLK_RSHIFT:
            key_toggle(&input_shiftKey, pressed);
            break;
        case SDLK_TAB:
        case SDLK_LALT:
        case SDLK_RALT:
        case SDLK_RETURN:
#ifdef USE_SDL3
        case SDLK_X:
#else
        case SDLK_x:
#endif
            key_toggle(&input_menu, pressed);
            break;
        case SDLK_SPACE:
        case SDLK_LCTRL:
        case SDLK_INSERT:
#ifdef USE_SDL3
        case SDLK_C:
#else
        case SDLK_c:
#endif
            key_toggle(&input_attack, pressed);
            break;
        default:
            break;
    }
}
