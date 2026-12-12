/*
 * view3d.h - FirstPersonView: the F7 renderer, as a class.
 *
 * The frame is a software renderer in the spirit of Prelude of the
 * Chambered's Bitmap3D, adapted to Minicraft's world: rock and ore squares
 * rise as stepped voxel terraces, water, lava and holes sit in sunken
 * sectors, trees, cacti, mobs and dropped items are camera-facing
 * billboards, furniture and crops are crossed quads, and cloud squares on
 * the sky level are puffed cotton volumes. The finished picture is a 24-bit
 * RGB viewport 288 pixels wide and 176 tall, which leaves the bottom 16 rows
 * free for the game's own HUD.
 *
 * WHY THIS IS A CLASS
 *
 * It used to be a file of free functions over one file-scope struct named
 * `v3`: twenty-one fields, seven of them the camera's, all touched directly
 * by forty-odd functions. That reads like C written by someone who had never
 * heard of objects, and it is the opposite of how the rest of this port is
 * organised - Tile, Level, Entity, Mob, Player, Screen are all structs with
 * method pointers, exactly as the Java original has them.
 *
 * The methods here follow the same convention, so a method call reads the
 * way the Java would:
 *
 *     view->render(view, level, player, false);
 *     view->setEnabled(view, true);
 *     uint32_t c = view->rgbAt(view, x, y);
 *
 * What is deliberately NOT a virtual method is the rasteriser's inner loop.
 * Java's JIT inlines the hot paths; C has no JIT, so an indirect call per
 * pixel would cost more than the entire optimisation budget. The class
 * boundary therefore sits at the pass level - one method call per wall face,
 * per floor scanline, per sprite - and everything inside a pass stays a
 * PRIVATE function the compiler can flatten. That is the same trade the JIT
 * makes, spelled out.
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
#include "camera.h"
#include "framebuffer.h"
#include "lightgrid.h"

/* 288x176 leaves the bottom 16 rows (HEIGHT - 16 .. HEIGHT) for the 2D HUD. */
#define VIEW3D_W 288
#define VIEW3D_H 176

struct Level;
struct Player;
struct Entity;
struct Screen;

/*
 * Everything one instance of the 3D view owns.
 *
 * The struct is visible, as Tile's and Level's are, because the game holds
 * one by value and because the rasterisers in view3d.c take it as `this`.
 * What changed from the old layout is that the twenty-one loose fields are
 * now three embedded class instances plus the per-frame scratch the renderer
 * genuinely needs:
 *
 *   cam     where the eye is and how it projects  (camera.c)
 *   fb      the three pixel/depth buffers         (framebuffer.c)
 *   light   the half-tile light lattice           (lightgrid.c)
 */
typedef struct FirstPersonView FirstPersonView;

typedef void      (*view_init_fn)          (FirstPersonView* this);
typedef void      (*view_free_fn)          (FirstPersonView* this);
typedef size_t    (*view_buffer_bytes_fn)  (FirstPersonView* this);
typedef boolean   (*view_enabled_fn)       (FirstPersonView* this);
typedef void      (*view_set_enabled_fn)   (FirstPersonView* this, boolean enabled);
typedef void      (*view_reset_camera_fn)  (FirstPersonView* this, struct Player* player,
                                            boolean snapYaw);
typedef int       (*view_facing_dir_fn)    (FirstPersonView* this);
typedef void      (*view_player_tick_fn)   (FirstPersonView* this, struct Player* player);
typedef void      (*view_render_fn)        (FirstPersonView* this, struct Level* level,
                                            struct Player* player, boolean dimmed);
typedef uint32_t  (*view_rgb_at_fn)        (FirstPersonView* this, int x, int y);
typedef void      (*view_set_yaw_fn)       (FirstPersonView* this, double radians);
typedef void      (*view_debug_yaw_fn)     (FirstPersonView* this, double* out);

/* Per-frame sprite reference, sorted by depth before drawing. */
typedef struct ViewSprRef ViewSprRef;

struct FirstPersonView {
    /* --- methods, installed by view3d_create() --- */

    /* Allocates the buffers and builds the procedural textures. Idempotent. */
    view_init_fn init;

    /* Releases every buffer this object owns. Safe to call more than once. */
    view_free_fn free;

    /* Bytes currently reserved by the renderer's own framebuffers. */
    view_buffer_bytes_fn buffer_bytes;

    /* F7 toggle state. 2D rendering is untouched while this is false. */
    view_enabled_fn enabled;
    view_set_enabled_fn set_enabled;

    /*
     * Drops accumulated sub-pixel movement and turn inertia. Called on
     * toggle, respawn and level changes so stale input never pushes the
     * player after a transition. When `snapYaw` is true, aligns the camera
     * to player->mob.dir.
     */
    view_reset_camera_fn reset_camera;

    /* Nearest Minicraft cardinal direction (0=S, 1=N, 2=W, 3=E). */
    view_facing_dir_fn facing_dir;

    /*
     * First-person controller, called once per fixed game tick from
     * render3d_tick(). Updates yaw with POTC turn inertia, steers
     * forward/back along the camera, walks the player through mob_move()
     * on vanilla's even-tick cadence, and restores mob.dir to the camera's
     * cardinal facing.
     */
    view_player_tick_fn player_tick;

    /* Draws one frame into the internal RGB buffer. */
    view_render_fn render;

    /* Reads back 0x00RRGGBB at (x, y) inside VIEW3D_W x VIEW3D_H. */
    view_rgb_at_fn rgbAt;

    /* Test hooks: the camera's yaw, in radians in / degrees out. */
    view_set_yaw_fn set_yaw;
    view_debug_yaw_fn debug_yaw;

    /* --- state --- */

    boolean initialized;
    boolean isEnabled;

    /* Turn inertia and head bob, the controller's leftovers. */
    double rota;
    double turnBob;
    double bobPhase;
    double bob;
    double accX, accZ;

    /* The embedded classes. */
    Camera cam;
    Framebuffer fb;
    LightGrid light;

    /* Depth of the nearest wall per screen column, for the sprite pass. */
    float zWall[VIEW3D_W];

    /* Per-frame lights, gathered before the lattice is built. */
    struct M7LightStack* lightStack;

    /* Per-frame sprite references, sorted by depth. */
    ViewSprRef* refs;
    int numRefs;

    /* Scratch screen the entity and tile sprites are drawn on. */
    struct Screen* scratch;
    boolean scratchReady;

    /* The last level rendered, used to notice a level change. */
    struct Level* frameLevel;

    /* The bare hand, 8x8, drawn when nothing is held. */
    uint32_t fistTex[64];
};

/*
 * The one instance the game uses. Java: `public static final Bitmap3D game =
 * new Bitmap3D();` in Prelude's Game class. Defined in view3d.c and
 * initialised by the static constructor view3d_create().
 */
PUBLIC extern FirstPersonView firstPersonView;

/* Java-style static constructor: builds the instance and installs methods. */
PUBLIC void view3d_create(void);

/* Thin wrappers, so the rest of the tree keeps calling the same names it
 * always did. Each one forwards to the instance; none of them is a second
 * implementation. */
PUBLIC void view3d_init(void);
PUBLIC size_t view3d_buffer_bytes(void);
PUBLIC void view3d_free(void);
PUBLIC boolean view3d_is_enabled(void);
PUBLIC void view3d_set_enabled(boolean enabled);
PUBLIC void view3d_reset_camera(struct Player* player, boolean snapYaw);
PUBLIC int view3d_facing_dir(void);
PUBLIC void view3d_player_tick(struct Player* player);
PUBLIC void view3d_render(struct Level* level, struct Player* player, boolean dimmed);
PUBLIC uint32_t view3d_rgb_at(int x, int y);
PUBLIC void view3d_set_yaw(double rad);
PUBLIC void view3d_debug_yaw(double* out);

#endif /* GFX_3D_VIEW3D_H_ */
