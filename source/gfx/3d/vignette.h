/*
 * vignette.h - The "something is close" warning of the first-person mode (no Java
 * counterpart).
 *
 * When a hostile mob walks up to the player the edges of the 3D picture fade to
 * black, the closer the mob the stronger the effect. The point is the view from
 * behind: in first person the player cannot see a zombie coming up the back of
 * their neck, but the border of the picture changes. The flat game has no vignette
 * on purpose, because every mob on screen is already in plain sight.
 *
 * Two halves, one number:
 *
 *   1. vignette_tick() runs once per game tick, finds the nearest hostile mob and
 *      moves `vignette_strength` (0..255) towards a target that depends only on
 *      that distance. It rises fast, so a mob that lunges is noticed, and falls
 *      slowly, so a mob that wanders off does not make the picture blink. Nothing
 *      in the simulation reads the value back: the vignette changes how a 3D frame
 *      looks and nothing else.
 *
 *   2. The blitter runs each 3D pixel through vignette_apply_rgb(). Only world
 *      pixels go through it; the HUD bar and the menus are palette pixels the 3D
 *      pass never owned, so they keep their colours. The fade is not a smooth ramp
 *      but a few brightness steps mixed with the 4x4 ordered dither of the cave
 *      darkness (screen_dither), so the border has the same stippled look as the
 *      rest of the game.
 */
#ifndef GFX_3D_VIGNETTE_H_
#define GFX_3D_VIGNETTE_H_ 1

#include <stdint.h>

#include "../../entity/player.h"
#include "../../level/level.h"
#include "../../utils/javalang.h"

/*
 * Current strength, 0 (off) to 255 (a hostile mob is next to the player).
 * Public so the blitter can skip the whole effect with one compare.
 */
extern int vignette_strength;

/* Switches the effect off at once: a new game must not inherit the last one's. */
PUBLIC void vignette_reset(void);

/*
 * One game tick: looks at the mobs of `level` and moves the strength towards
 * what the nearest hostile one asks for. Call it after the level has ticked.
 */
PUBLIC void vignette_tick(Level* level, Player* player);

/*
 * The colour `rgb` (0x00RRGGBB) of the world pixel at (x, y), stepped towards
 * black by the current strength, dithered by the pixel's screen position. Returns `rgb` unchanged when the effect is
 * off or (x, y) is outside the world area.
 */
PUBLIC uint32_t vignette_apply_rgb(uint32_t rgb, int x, int y);

/* Releases the edge table built on first use. Safe to call when it never was. */
PUBLIC void vignette_free(void);

#endif /* GFX_3D_VIGNETTE_H_ */
