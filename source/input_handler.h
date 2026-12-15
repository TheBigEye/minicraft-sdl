/*
 * input_handler.h - Keyboard state for the six game actions
 *                  (Java: com.mojang.ld22.InputHandler).
 *
 * Every Key counts the presses since the last game tick, and the game code
 * "absorbs" them one by one, so that a single tap is noticed exactly once
 * even if it happens between ticks.
 */
#ifndef INPUT_HANDLER_H_
#define INPUT_HANDLER_H_ 1

#include "utils/javalang.h"

#include "sdl_compat.h"

typedef struct Key Key;

struct Key {
    /* Press count since the last tick, and how many of them were consumed.
     * Java: `private int presses, absorbs` */
    int presses, absorbs;
    /* Held right now. Java: `private boolean down` */
    boolean down;
    /* One unconsumed press pending. Java: `private boolean clicked` */
    boolean clicked;
};

/* The six tracked actions: movement, attacking and opening menus.
 * Java: `public Key up, down, left, right, attack, menu` */
extern Key input_up, input_down, input_left, input_right, input_attack, input_menu;

/*
 * The same keys, split by what the finger physically pressed, for the 3D
 * mode only.
 *
 * In two dimensions A and D walk sideways and the arrows walk in four
 * directions, and both feed `left`/`right` exactly as the original game
 * does. The first-person mode needs A and D to turn the camera and the
 * vertical arrows to walk, which is the same key set read differently -
 * so the physical presses are kept apart here, while `left` and `right`
 * keep mirroring both halves and no 2D behaviour changes.
 */
extern Key input_turnLeft, input_turnRight, input_walkForward, input_walkBack;

/*
 * F7, the first-person view's toggle. It is fed from the event loop like
 * every other key so that the renderer never has to ask SDL anything
 * directly - the three SDL generations disagree about how.
 */
extern Key input_toggleKey;

/*
 * -DGODMODE: left/right Shift, held down as a modifier for the level-jump
 * keys. It is a plain Key of its own rather than an event modifier mask
 * because SDL1, SDL2 and SDL3 disagree about where the mask lives, and
 * because reading it here keeps the event loop ignorant of build flags.
 * Only the debug builds look at it; in a normal build it is registered and
 * never read.
 */
extern Key input_shiftKey;

/* Registers a press (true) or a release (false); counts the press for this
 * tick. Java: Key.toggle(boolean pressed) */
PUBLIC void key_toggle(Key* this, boolean pressed);

/* Turns the pending presses into `clicked`, at most one per game tick.
 * Java: Key.tick() */
PUBLIC void key_tick(Key* this);

/* Maps an SDL keysym to an action and forwards the transition. */
#ifdef USE_SDL1
PUBLIC void input_toggle(SDLKey key, boolean pressed);
#else
PUBLIC void input_toggle(SDL_Keycode key, boolean pressed);
#endif /* USE_SDL1 */

/* Ticks all six keys; called once per game tick. Java: InputHandler.tick() */
PUBLIC void input_tick(void);


/*
 * Switches the movement keys between their flat meaning (arrows walk and
 * strafe) and their first-person meaning (vertical walks, horizontal turns).
 */
PUBLIC void input_set_first_person(boolean on);

/*
 * Tells the input layer whether a menu is up.
 *
 * While one is, the movement keys go to the keys the menus read
 * (up/down/left/right) instead of driving the first-person controller, and
 * render3d_tick() leaves the player alone. Without this, using a crafting
 * table from the 3D view gave a menu that could not be navigated with the
 * arrows, while the arrows walked the player around behind it.
 */
PUBLIC void input_set_menu_open(boolean open);

/* True while a menu is up. Read by the 3D mode to stay out of the way. */
PUBLIC boolean input_menu_open(void);

/*
 * Releases all six keys and drops any unconsumed presses. C-only: called
 * when the window loses focus, because SDL never delivers the KEY_UP of a
 * key that was released in another window while this one had no focus.
 */
PUBLIC void input_release_all(void);

#endif /* INPUT_HANDLER_H_ */
