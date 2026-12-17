/*
 * render3d.h - The 3D mode's whole public surface
 *              (C-only: the one header the game includes).
 *
 * The 3D renderer is a minimal seam: it must not modify the game and must
 * not depend on its internals. This header is that seam, and
 * it is deliberately four functions wide.
 *
 * The game says three things to it: "draw this frame", "give me the RGB at
 * this pixel", and "tidy up". `render3d_frame()` returns true when the
 * first-person view filled its own buffer, and the presentation code then
 * asks `render3d_rgb_at()` for the truecolor pixels that the palette
 * screen left transparent. Everything else - the camera, the keys, the
 * z-buffer, the lighting - happens on the far side and is invisible here.
 *
 * The files under gfx/3d never call into game.c and never write to a
 * Level, an Entity or the player. What they read, they read through the
 * same public methods the rest of the game calls.
 */
#ifndef GFX_3D_RENDER3D_H_
#define GFX_3D_RENDER3D_H_ 1

#include <stdint.h>

#include "../screen.h"
#include "../../utils/javalang.h"

/*
 * Draws the frame if the mode is on. Returns true when the first-person
 * view has produced a picture for this frame; the caller then skips its own
 * world pass but still draws its HUD and menus over it. Returns false when
 * the mode is off, or when it could not allocate itself, in which case the
 * game looks exactly as it did before.
 */
PUBLIC boolean render3d_frame(Screen* screen);

/*
 * One game tick of the mode: advances the camera and walks the player.
 *
 * Called from the game's fixed-step loop (sixty times a second), NOT from
 * render3d_frame(). Movement has to be a function of time, not of frame rate.
 */
PUBLIC void render3d_tick(void);

/*
 * Takes the swing the crosshair asked for, when the tile it is on is one the
 * flat game's twelve-pixel probe could not have named - a diagonal neighbour,
 * or a cardinal one the player is standing too close to the far edge of their
 * own tile to reach.
 *
 * Called from game_tick() BEFORE the level ticks, because that is where the
 * player's own swing runs: this consumes the click so the flat path cannot
 * also swing at the wrong tile in the same tick. Returns whether it took the
 * swing; false leaves everything to the flat game, entity boxes included.
 */
PUBLIC boolean render3d_aimed_swing(void);

/*
 * The colour at (x, y) of the current frame, packed 0x00RRGGBB. Only
 * meaningful for pixels the 3D mode drew, which are exactly the ones the
 * caller's screen still holds as index 255.
 */
PUBLIC uint32_t render3d_rgb_at(int x, int y);

/* The viewport the RGB picture occupies, above the HUD strip. */
PUBLIC int render3d_view_width(void);
PUBLIC int render3d_view_height(void);

/*
 * Whether F7 is down right now. The renderer does not read SDL directly (the
 * three SDL generations disagree about how to ask), so the key is carried on
 * the game's own input state and read through here.
 */
PUBLIC boolean render3d_toggle_down(void);

/*
 * True while the first-person mode is on. game.c does not need it - the
 * return value of render3d_frame() says the same thing, later - but the
 * smoke test and a future options menu do.
 */
PUBLIC boolean render3d_active(void);

/*
 * Switches the mode on or off without the keyboard, exactly as F7 would.
 */
PUBLIC void render3d_set(boolean on);

/*
 * Releases everything the mode allocated. Called once on exit; harmless if
 * the mode was never switched on.
 */
PUBLIC void render3d_free(void);

#endif /* GFX_3D_RENDER3D_H_ */
