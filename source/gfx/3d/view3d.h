/*
 * view3d.h - First-person three-dimensional view, toggled with F7.
 *
 * The frame is a software renderer in the spirit of Prelude of the
 * Chambered's Bitmap3D, adapted to Minicraft's world: rock and ore squares
 * rise as stepped voxel terraces, water, lava and holes sit in sunken
 * sectors, trees, cacti, mobs and dropped items are camera-facing
 * billboards, furniture and crops are crossed quads, and cloud squares on
 * the sky level are puffed cotton volumes. The finished picture is a
 * 24-bit RGB viewport 288 pixels wide and 176 tall, which leaves the
 * bottom 16 rows free for the game's own HUD.
 *
 * Nothing here touches the simulation. Turning only steers the camera and
 * snaps the player's facing to the nearest cardinal, so mining, combat,
 * furniture use, knockback, swimming and the stairs all run exactly as they
 * do in two dimensions.
 */
#ifndef GFX_3D_VIEW3D_H_
#define GFX_3D_VIEW3D_H_

#include <stdint.h>

#include "../../utils/javalang.h"

/* 288x176 leaves the bottom 16 rows (HEIGHT - 16 .. HEIGHT) for the 2D HUD. */
#define VIEW3D_W 288
#define VIEW3D_H 176

struct Level;
struct Player;

/* Lazily allocates buffers and builds procedural textures once. */
PUBLIC void view3d_init(void);

/* Bytes currently reserved by the renderer's own framebuffers. */
PUBLIC size_t view3d_buffer_bytes(void);

/* Releases every buffer the renderer owns. Safe to call more than once. */
PUBLIC void view3d_free(void);

/* F7 toggle state (off by default; 2D rendering is untouched while off). */
PUBLIC boolean view3d_is_enabled(void);
PUBLIC void view3d_set_enabled(boolean enabled);

/*
 * Drops accumulated sub-pixel movement and turn inertia. Called on toggle,
 * respawn and level changes so stale input never pushes the player after a
 * transition. When `snapYaw` is true, aligns the camera to mob.dir.
 */
PUBLIC void view3d_reset_camera(struct Player* player, boolean snapYaw);

/* Nearest Minicraft cardinal direction (0=S, 1=N, 2=W, 3=E) of the camera. */
PUBLIC int view3d_facing_dir(void);

/*
 * First-person controller called from player_tick() where vanilla reads
 * arrow keys and calls mob_move(). Updates yaw (left/right arrows) with
 * POTC turn inertia, steers forward/back (up/W, down/S) and strafe (A/D)
 * along the camera, calls mob_move() on vanilla's even-tick cadence and
 * then restores mob.dir to the camera's cardinal facing.
 */
PUBLIC void view3d_player_tick(struct Player* player);

/*
 * Renders the 3D viewport into an internal 24-bit RGB buffer. `dimmed`
 * darkens the frame while unfocused, as POTC's Screen.render() does.
 */
PUBLIC void view3d_render(struct Level* level, struct Player* player, boolean dimmed);

/* Reads back 0x00RRGGBB at (x, y) inside VIEW3D_W x VIEW3D_H. */
PUBLIC uint32_t view3d_rgb_at(int x, int y);

#endif /* GFX_3D_VIEW3D_H_ */
