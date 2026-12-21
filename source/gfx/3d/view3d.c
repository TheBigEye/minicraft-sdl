/*
 * view3d.c - The first-person renderer behind F7.
 *
 * A software rasteriser after Prelude of the Chambered. Every frame writes a
 * depth and a 16-bit texture coordinate per pixel into two flat buffers, and
 * light is applied at the end. Walls, terraces, floors, clouds and sprites all
 * share one z-buffer, so correctness does not depend on the drawing order, only
 * speed does.
 *
 * The world is read through Level and Tile, the same objects the flat game
 * draws, and never modified. Textures come from Minicraft's own render()
 * methods through texture3d, so the connectors, seams and edges of the flat art
 * survive into the view without being redrawn.
 */

#include "view3d.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "texture3d.h"
#include "world3d.h"
#include "../color.h"
#include "../daylight.h"
#include "../../entity/entity_id.h"
#include "../../entity/furniture.h"
#include "../../entity/glowworm.h"
#include "../../entity/item_entity.h"
#include "../../entity/mob.h"
#include "../../entity/player.h"
#include "../../entity/particle/text_particle.h"
#include "../../entity/slime.h"
#include "../../entity/zombie.h"
#include "../../extern/icons_data.h"
#include "../../game.h"
#include "../../updater.h"
#include "../../world.h"
#include "../../input_handler.h"
#include "../../item/item.h"
#include "../../level/level.h"
#include "../../level/tile/tile.h"
#include "../../utils/fastmath.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define VIEW3D_NEAR        0.02
#define VIEW3D_WALL_RADIUS 40
#define VIEW3D_VIEW_DIST   30.0
#define VIEW3D_SPR_RADIUS  16
/*
 * Distance at which the surface fog reaches full strength, in blocks.
 *
 * The value is derived rather than picked: it has to be nearer than the last
 * thing drawn, or that thing appears out of thin air with nothing hiding it.
 *
 * Walls and floors are culled at VIEW3D_VIEW_DIST (30) and sprites (trees,
 * cacti, mobs) at VIEW3D_SPR_RADIUS (16). The sprites win, and by a lot: a
 * tree at 16 blocks was popping into a view that was only 45% fogged, which
 * reads as a hard-edged card slapped onto the sky. So the fog closes at 14, two
 * blocks inside the sprite radius, and every sprite that can be drawn is at
 * least 85% dissolved before its first frame.
 *
 * Everything further out is opaque air by then, which also hides where the
 * geometry stops, so the horizon never shows the edge.
 */
#define VIEW3D_FOG_CLOSE    12.0
/*
 * How far liquids and holes sit below the floor, in blocks: half a game pixel,
 * and a block is 16 pixels tall, so 0.5 px is 1/32 of a block. The surface
 * never lands at the same depth as the sand or dirt beside it, which is what
 * stops a shoreline from flickering.
 */
#define VIEW3D_SUNK        (0.5 / 16.0)
#define VIEW3D_EYE_HEIGHT  0.68

/* Half-tile light grid covering 32x32 tiles around the camera. */
#define LG_DIM   64
#define LG_TILES 32

#define VIEW3D_MAX_LIGHTS 160
#define VIEW3D_MAX_REFS   1024
#define VIEW3D_SCRATCH    48
/*
 * Floating text (damage numbers). The flat game draws one 8x8 glyph per
 * character and raises it by zz in the same pixels, so one text pixel is one
 * art pixel on both axes and the number keeps the flat game's proportions: it
 * rises about three and a half times its own height and falls back onto the
 * ground.
 */
#define VIEW3D_TEXT_SCALE (1.0 / 32.0)   /* blocks per text pixel */
#define VIEW3D_TEXT_ROW   34             /* scratch row the particle's y maps to */
#define VIEW3D_TEXT_H     9              /* 8 glyph rows + 1 shadow row */

#define VIEW3D_RGB(r, g, b) ((uint32_t) (((r) << 16) | ((g) << 8) | (b)))



typedef enum View3dRefKind {
    VIEW3D_REF_NONE,
    VIEW3D_REF_TILE,
    VIEW3D_REF_ENTITY
} View3dRefKind;



/*
 * Per-frame projection of integer map corners. Adjacent wall faces read the
 * same screen X and inverse depth at their shared corner, so column ownership
 * [ceil(sx - 0.5)) cannot leave a 1 px crack between them.
 */
#define VIEW3D_VERT_DIM ((VIEW3D_WALL_RADIUS + 2) * 2 + 1)

typedef struct View3dVert {
    double r;
    double d;
    boolean valid;
} View3dVert;

/* C-only: about 173 KB, allocated by view3d_init() and freed with the view. */
PRIVATE View3dVert* vertCache = null;
PRIVATE int vertOrgX, vertOrgZ;

/*
 * The one instance, as a Java class would hold one static field.
 *
 * Each group of fields lives in its own embedded class: the seven camera fields
 * in cam, the three buffers in fb, the six light-lattice arrays in light. The
 * controller scratch (rota, turnBob, bobPhase, bob, accX, accZ) and the
 * per-frame sprite list stay here, since they belong to this class alone.
 */
typedef struct M7Light {
    double x, z;
    double radius;
    double invRadius;
    int r, g, b;
} M7Light;

/* Fixed-capacity per-frame storage, defined here and owned by the view. */
typedef struct M7LightStack {
    M7Light items[VIEW3D_MAX_LIGHTS];
    int count;
} M7LightStack;

struct ViewSprRef {
    float depth;
    View3dRefKind kind;
    int a, b;
    Entity* ent;
};

PUBLIC FirstPersonView firstPersonView;

/* A shorter name, so the rasterisers read like the old ones did. */
#define v3 firstPersonView


/* --- small helpers --------------------------------------------------- */


PRIVATE int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}


PRIVATE double clamp_double(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/*
 * Reduce an angle to [-pi, pi) without libm.
 *
 * This used to be fmod(). On i386 with glibc 2.39 (Ubuntu 24.04, LP#2036283,
 * Debian #1070872) libm.a lost fmod and fmodf, so a static 32-bit link fails
 * with "undefined reference to `fmod'". The bare ISO build links the game
 * against the static i386 libm, and the SDL workaround (ac_cv_func_fmod=no in
 * config/bare/build.py) does not cover our own code. floor() is unaffected.
 *
 * The loop runs at most twice per call: the caller only gets here once the yaw
 * has passed 4*pi, and every use is a visual angle where "same direction,
 * different turn count" is what is wanted.
 */
PRIVATE double wrap_angle_double(double a) {
  const double tau = 2.0 * M_PI;

  a -= tau * floor(a / tau);

  if (a >= M_PI) a -= tau;
  if (a < -M_PI) a += tau;

  return a;
}


PRIVATE uint32_t scale_color(uint32_t c, int num, int den) {
    int r = ((int) ((c >> 16) & 255u)) * num / den;
    int g = ((int) ((c >> 8) & 255u)) * num / den;
    int b = ((int) (c & 255u)) * num / den;

    return VIEW3D_RGB(clamp_int(r, 0, 255), clamp_int(g, 0, 255), clamp_int(b, 0, 255));
}


/*
 * The colour of the light of the world this frame, one multiplier per channel
 * (0..255, 255 = untouched). Above ground it follows the day and night cycle
 * (see daylight.h); underground there is no day, and it stays at 255 because the
 * caves have no daylight to take away.
 *
 * It is read where the surface gets its light (the light grid's base), where the
 * sky is painted, and where the fog and the sea take their colour from the sky,
 * so that all four go dark and orange together.
 */
PRIVATE int view3d_ambientR = 255;
PRIVATE int view3d_ambientG = 255;
PRIVATE int view3d_ambientB = 255;


/*
 * How much of the night's stars show on the surface in this frame, 0 (none) to
 * 255, from the same ambient light: they come out as the dusk deepens and are
 * full at the dead of night.
 */
PRIVATE int view3d_starVisibility = 0;


/* Set while the sprite being drawn lights itself (see FB_FLAG_EMISSIVE). */
PRIVATE boolean view3d_spriteEmissive = false;


/* `c` with the ambient light of the frame applied. */
PRIVATE uint32_t tint_ambient(uint32_t c) {
    int r = ((int) ((c >> 16) & 255u)) * view3d_ambientR / 255;
    int g = ((int) ((c >> 8) & 255u)) * view3d_ambientG / 255;
    int b = ((int) (c & 255u)) * view3d_ambientB / 255;

    return VIEW3D_RGB(r, g, b);
}


/*
 * A stone column: a tile that fills the space above the floor with rock, gets a
 * terrain height, and whose neighbours draw faces against it where it ends.
 *
 * Ores are not columns. They are billboards, a flat sprite of nuggets hung in
 * front of the cave wall, so for the geometry a vein is open space. That lets
 * the rock beside it paint its own wall on that face, which becomes the
 * backdrop of the sprite. As a column the rock would treat the face as filled,
 * draw nothing against it, and the sprite would sit in a niche carved out of
 * the rock: a stone pocket with ore on the back, the "wall with a picture on
 * it" look this is meant to avoid.
 *
 * Collision is unaffected. That is tile_may_pass(), and oretile_may_pass()
 * still returns false, so a vein is as solid to walk into as it was.
 */
PRIVATE boolean is_solid_block_id(TileId id) {
    return id == TILE_ROCK || id == TILE_HARD_ROCK;
}


/* Do we build wall faces for this tile? Same set as the columns above. */
PRIVATE boolean is_wall_id(TileId id) {
    return id == TILE_ROCK || id == TILE_HARD_ROCK;
}


PRIVATE boolean is_sunken_id(TileId id) {
    return id == TILE_WATER || id == TILE_LAVA || id == TILE_HOLE || id == TILE_INFINITE_FALL;
}


PRIVATE boolean is_ore_id(TileId id) {
    return id == TILE_IRON_ORE || id == TILE_GOLD_ORE || id == TILE_GEM_ORE;
}


PRIVATE boolean has_vegetation_id(TileId id) {
    return id == TILE_TREE || id == TILE_CACTUS || id == TILE_CLOUD_CACTUS
        || id == TILE_FLOWER || id == TILE_TUSSOCK || id == TILE_WHEAT
        || id == TILE_TREE_SAPLING || id == TILE_CACTUS_SAPLING
        || is_ore_id(id);
}


PRIVATE TileId tile_at(Level* level, int x, int z) {
    return level->get_tile(level, x, z)->id;
}


/* --- lifecycle and controller ---------------------------------------- */


/* 8x8 bare hand: Minicraft skin tones over the blue shirt cuff. */
PRIVATE void build_fist(void) {
    STATIC const char* art[8] = {
        "..1111..",
        ".124421.",
        "12433421",
        "12333321",
        "12333321",
        ".122221.",
        ".156651.",
        "..1111.."
    };
    STATIC const uint32_t pal[7] = {
        0,
        VIEW3D_RGB(42, 22, 12),
        VIEW3D_RGB(178, 118, 76),
        VIEW3D_RGB(228, 172, 128),
        VIEW3D_RGB(250, 208, 164),
        VIEW3D_RGB(38, 68, 168),
        VIEW3D_RGB(86, 128, 232)
    };

    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            char ch = art[y][x];

            v3.fistTex[x + y * 8] = ch == '.' ? 0xFFFFFFFFu : pal[ch - '0'];
        }
    }
}


PRIVATE void view3d_init_impl(FirstPersonView* this) {
    (void) this;
    if (v3.initialized) return;

    tex3d_art_init();

    /*
     * The three pixel buffers belong to the Framebuffer class. It owns the
     * allocation, the z-test and the readback; before that the same arrays were
     * allocated here and two of them were freed only when an allocation failed,
     * which leaked them on every shutdown.
     */
    if (!framebuffer_create(&v3.fb)) return;

    memset(v3.fb.rgb, 0, VIEW3D_PIXELS * sizeof(uint32_t));

    v3.scratch = new(Screen);
    screen_create(v3.scratch, VIEW3D_SCRATCH, VIEW3D_SCRATCH, &icons_spritesheet);
    v3.scratchReady = true;

    v3.lightStack = new(M7LightStack);
    v3.refs = new_array(struct ViewSprRef, VIEW3D_MAX_REFS);

    vertCache = new_array(View3dVert, VIEW3D_VERT_DIM * VIEW3D_VERT_DIM);

    if (!v3.lightStack || !v3.refs || !vertCache) {
        view3d_free();
        return;
    }

    build_fist();
    v3.initialized = true;
}


/*
 * Releases every buffer the renderer owns: the texture buffer, the depth
 * buffer, the frame buffer the blitter reads and the scratch screen the sprite
 * work is done on. The first three used to be freed only on a failed
 * allocation and the scratch screen never, so a session leaked a few hundred
 * kilobytes at shutdown.
 *
 * `initialized` goes back to false, so a later view3d_init() rebuilds
 * everything instead of writing into freed memory.
 */
PRIVATE void view3d_free_impl(FirstPersonView* this) {
    (void) this;
    if (v3.scratchReady) {
        screen_free(v3.scratch);
        delete(v3.scratch);
        v3.scratchReady = false;
    }

    framebuffer_free(&v3.fb);

    delete(v3.lightStack);
    delete(v3.refs);
    delete(vertCache);

    v3.initialized = false;
}


PRIVATE size_t view3d_buffer_bytes_impl(FirstPersonView* this) {
    (void) this;
    return framebuffer_bytes(&v3.fb);
}



PRIVATE boolean view3d_is_enabled_impl(FirstPersonView* this) {
    (void) this;
    return v3.isEnabled && v3.initialized;
}


PRIVATE void view3d_set_enabled_impl(FirstPersonView* this, boolean enabled) {
    (void) this;
    if (enabled) view3d_init();
    v3.isEnabled = enabled && v3.initialized;
}


/* Test hook: the camera's yaw in degrees. Not part of the game's API. */
PRIVATE void view3d_debug_yaw_impl(FirstPersonView* this, double* out) {
    (void) this;
    if (!out) return;
    *out = v3.cam.yaw * 180.0 / M_PI;
}


/* Test hook: points the camera at a known heading. Not part of the API. */
PRIVATE void view3d_set_yaw_impl(FirstPersonView* this, double rad) {
    (void) this;
    v3.rota = 0.0;
    v3.cam.yaw = rad;
}


PRIVATE int view3d_facing_dir_impl(FirstPersonView* this) {
    (void) this;
    /* yaw = 0 looks north (-y, dir 1), pi/2 east (+x, dir 3), pi south (0). */
    double a = v3.cam.yaw;

    while (a < 0.0) a += 2.0 * M_PI;
    while (a >= 2.0 * M_PI) a -= 2.0 * M_PI;

    int quad = (int) floor(a / (M_PI * 0.5) + 0.5) & 3;

    switch (quad) {
        case 0: return 1;   /* north */
        case 1: return 3;   /* east */
        case 2: return 0;   /* south */
        default: return 2;  /* west */
    }
}


/*
 * The tile the crosshair is on.
 *
 * The flat game never asks: the player faces one of four directions, so "in
 * front" is a probe twelve pixels along that axis. Here the camera turns
 * freely, and at forty-five degrees the crosshair sits on the tile diagonally
 * across the corner, which the probe cannot name, so the swing lands on empty
 * ground. Trees, cacti and ores are the ones you notice: they are billboards
 * (see has_vegetation_id) hung in the middle of their tile instead of rock
 * columns you bump into, so the sprite covers a wide angle of the screen while
 * its tile is a corner neighbour.
 *
 * So walk the tile grid along the camera's own ray. It is the axis-aligned walk
 * the floor caster uses, in two dimensions, and it costs a few operations per
 * swing, not per frame and not per pixel.
 *
 * Two rules keep it honest:
 *
 *   1. Only the eight tiles the player touches count. Diagonal reach is 1.41
 *      blocks instead of the flat game's 1.25, the same arm's length by any
 *      reasonable reading, and it cannot stretch to two blocks.
 *   2. The player's own tile never counts. Flowers, tussocks, wheat and saplings are
 *      walkable, and a swing should not hit the ground underfoot.
 *
 * The first targetable tile along the ray wins: rock and hard rock (the columns
 * that rise above the eye and really do occlude), and everything the billboard
 * pass draws (vegetation, ores, saplings, crops). Furniture is an entity here
 * and is targeted by the entity box instead.
 */
PRIVATE boolean view3d_aim_tile_impl(FirstPersonView* this, Level* level,
                                     Player* player, int* outX, int* outY) {
    (void) this;

    if (!v3.isEnabled || !level || !player || !outX || !outY) return false;

    double px = player->mob.entity.x / 16.0;
    double pz = player->mob.entity.y / 16.0;

    int ptx = (int) floor(px);
    int ptz = (int) floor(pz);

    /*
     * Forward is (sin yaw, -cos yaw): yaw 0 looks north (-z), pi/2 east (+x).
     * The cached cam.sin/cam.cos are refreshed by the renderer only and this
     * runs from the tick, so they can be one frame of turning stale. Recompute
     * them from the yaw the camera will actually use.
     */
    double dx = fastmath_sin(v3.cam.yaw);
    double dz = -fastmath_cos(v3.cam.yaw);

    int stepX = dx < 0.0 ? -1 : 1;
    int stepZ = dz < 0.0 ? -1 : 1;

    double tDeltaX = dx != 0.0 ? fabs(1.0 / dx) : VIEW3D_FAR;
    double tDeltaZ = dz != 0.0 ? fabs(1.0 / dz) : VIEW3D_FAR;

    double tMaxX = dx > 0.0 ? (ptx + 1.0 - px) / dx
                 : dx < 0.0 ? (ptx - px) / dx
                 : VIEW3D_FAR;
    double tMaxZ = dz > 0.0 ? (ptz + 1.0 - pz) / dz
                 : dz < 0.0 ? (ptz - pz) / dz
                 : VIEW3D_FAR;

    int tx = ptx;
    int tz = ptz;

    /* Two steps reach the diagonal neighbour; four is free and covers the eye
     * sitting exactly on a tile edge. */
    for (int i = 0; i < 4; ++i) {
        if (tMaxX < tMaxZ) {
            tx += stepX;
            tMaxX += tDeltaX;
        } else {
            tz += stepZ;
            tMaxZ += tDeltaZ;
        }

        int awayX = tx - ptx;
        int awayZ = tz - ptz;

        if (awayX < -1 || awayX > 1 || awayZ < -1 || awayZ > 1) return false;
        if (tx < 0 || tz < 0 || tx >= level->w || tz >= level->h) return false;

        TileId id = level->get_tile(level, tx, tz)->id;

        if (is_wall_id(id) || has_vegetation_id(id)) {
            *outX = tx;
            *outY = tz;
            return true;
        }
    }

    return false;
}


PRIVATE void view3d_reset_camera_impl(FirstPersonView* this, Player* player, boolean snapYaw) {
    (void) this;
    /* Called on world reset and level change: drop cached Level textures. */
    tex3d_art_invalidate();
    world3d_forget_level();

    v3.rota = 0.0;
    v3.turnBob = 0.0;
    v3.accX = 0.0;
    v3.accZ = 0.0;
    v3.bob = 0.0;

    if (player && snapYaw) {
        switch (player->mob.dir) {
            case 1: v3.cam.yaw = 0.0; break;
            case 3: v3.cam.yaw = M_PI * 0.5; break;
            case 0: v3.cam.yaw = M_PI; break;
            default: v3.cam.yaw = M_PI * 1.5; break;
        }
    }
}


/*
 * One tick of the first-person controller.
 *
 * It runs once per game tick, sixty times a second, from the fixed-step loop
 * that runs the simulation, and it is the only place the player moves while the
 * mode is on. Three things used to be wrong here, all from treating the camera
 * as something running alongside the game instead of inside it:
 *
 *   1. it ran from the renderer, once per frame, so the turning speed followed
 *      the frame rate instead of time;
 *   2. it called mob_move() itself while player_tick() moved the player too,
 *      because the mode also held the game's arrow keys down, so the player
 *      travelled at double speed in bursts;
 *   3. it read input_walkForward.down instead of the arrow key it was holding.
 *
 * So this function is the single authority: it owns the yaw and the sub-pixel
 * carry, and it moves the player by calling mob_move() on the cadence the flat
 * game uses. The game's arrow keys stay untouched, since in this mode they mean
 * nothing and holding them made player_tick() walk the player a second time.
 */
PRIVATE void view3d_player_tick_impl(FirstPersonView* this, Player* player) {
    (void) this;
    /*
     * Turning.
     *
     * Prelude's Player.tick() does not move the camera a fixed step per tick:
     * it accelerates to a cap and then bleeds the velocity away, which is what
     * gives the camera its weight. `rota` is that leftover velocity, clamped so
     * one tick cannot snap the view round. At a fixed 60 Hz the numbers below
     * are a real angular speed and do not change with the frame rate: 0.030 per
     * tick of acceleration, capped at 0.052, decaying by 0.42.
     */
    double turn = 0.0;

    if (input_turnLeft.down) turn -= 1.0;
    if (input_turnRight.down) turn += 1.0;

    v3.rota += turn * 0.030;
    v3.rota = clamp_double(v3.rota, -0.052, 0.052);
    v3.cam.yaw += v3.rota;
    v3.rota *= 0.42;

    if (v3.cam.yaw < -M_PI * 4.0 || v3.cam.yaw > M_PI * 4.0) {
        v3.cam.yaw = wrap_angle_double(v3.cam.yaw);
    }

    /* Turning the head swings the held item a little, as walking does. */
    v3.turnBob = v3.turnBob * 0.72 - v3.rota * 9.0;

    /*
     * Walking. W and S (or the vertical arrows) only: forward is where the
     * camera looks, back is the other way. There is no strafing, so the player
     * always faces the way they go.
     *
     * The input comes from input_walkForward and input_walkBack, the physical
     * keys, not from the game's up and down: those stay untouched so
     * player_tick() has nothing to walk with.
     */
    double fwd = 0.0;

    if (input_walkForward.down) fwd += 1.0;
    if (input_walkBack.down) fwd -= 1.0;

    /* Turning on the spot still has to look alive, so the idle bob keeps
     * running; it fades out with the walking one below. */
    if (fwd == 0.0) {
        v3.bob *= 0.86;
    }

    /*
     * Vanilla moves the player on even staminaRechargeDelay ticks only, and
     * keeping that gate is what puts the first-person gait on the flat game's
     * cadence. Reading it as "half speed" is the mistake that made water feel
     * wrong.
     *
     * In the flat game Player.tick() runs player_tick() once per tick and
     * player_tick() calls mob_tick() first, so the delay is decremented before
     * the gate is tested. A dive that starts with a full bar (delay 0) passes
     * on its first tick; the gate closes only during the recharge, which is what
     * makes a winded player slower.
     *
     * This controller used to skip the gate while swimming, on the theory that
     * mob_move() halves the swim speed by itself and the two cadences would
     * fight. They do not: mob_move() halves the distance per step and this gate
     * decides how many steps there are. Skipping it made the mode swim about
     * twice as fast as the flat game, 30 pixels per second against 13, and made
     * water feel abrupt, with speed slamming between full and dead stop
     * depending on where the two counters lined up.
     *
     * So the gate stays for both gaits, exactly as vanilla has it.
     */
    /*
     * The flat game's facing is the camera's heading, and it has to be right on
     * every tick, not only on the ticks that move the player.
     *
     * It used to be written inside the walking branch, so a player who turned on
     * the spot kept the facing of the last step: swing at a wall that is now in
     * front of the camera and the blow lands on the tile they walked towards a
     * second ago. Mining, use and combat all read mob.dir, so all three pointed
     * elsewhere. The walk is gated by the even-tick cadence, the facing is not.
     */
    player->mob.dir = view3d_facing_dir();

    if (player->staminaRechargeDelay % 2 != 0) {
        return;
    }

    /*
     * The cached pair, not a fresh sin()/cos(). set_yaw() already cached the
     * heading at the top of the frame, and recomputing here could disagree with
     * the projection used by the rest of the frame if a turn landed in between.
     */
    double s = camera_sin(&v3.cam);
    double c = camera_cos(&v3.cam);

    /*
     * Forward is (sin, -cos). Speed is one game pixel per move tick, which is
     * what vanilla walks. mob_move() takes whole pixels, so the sub-pixel
     * remainder is carried in accX/accZ instead of being lost.
     */
    const double speed = 1.0;
    double vx = fwd * s * speed;
    double vz = -fwd * c * speed;

    v3.accX = clamp_double(v3.accX + vx, -2.0, 2.0);
    v3.accZ = clamp_double(v3.accZ + vz, -2.0, 2.0);

    if (player->mob.hurtTime > 0) {
        /* mob_move() ignores input while hurt; don't store a lurch. */
        v3.accX = 0.0;
        v3.accZ = 0.0;
    }

    int mx = (int) v3.accX;
    int mz = (int) v3.accZ;

    v3.accX -= mx;
    v3.accZ -= mz;

    int oldX = player->mob.entity.x;
    int oldY = player->mob.entity.y;

    if (mx != 0 || mz != 0) {
        mob_move(&player->mob, mx, mz);

        /*
         * mob_move() picks the facing from the axis it was given, so write the
         * camera's heading back over it: the flat game needs a cardinal facing
         * for mining and combat, and the one that matters is the one the player
         * is looking at.
         */
        player->mob.dir = view3d_facing_dir();
    }

    /* Head bob follows the distance actually covered, not the keys: walking
     * into a wall shakes nothing, which is what sells the effect. */
    double dx = (double) (player->mob.entity.x - oldX);
    double dy = (double) (player->mob.entity.y - oldY);
    double walked = sqrt(dx * dx + dy * dy);

    v3.bobPhase += walked * 0.55;
    v3.bob = v3.bob * 0.6 + walked * 0.4;
}



/* --- tile textures ---------------------------------------------------- */


/* 0 = intact, 1..3 = mining crack stage from accumulated tile damage. */
PRIVATE int wall_crack_stage(Level* level, TileId id, int x, int z) {
    int hp;

    switch (id) {
        case TILE_ROCK:      hp = 50; break;
        case TILE_HARD_ROCK: hp = 200; break;
        default:        hp = 12; break;
    }

    int dmg = level->get_data(level, x, z);

    if (dmg <= 0) return 0;

    int stage = dmg * 3 / hp + 1;

    return clamp_int(stage, 1, 3);
}


/* --- lights ------------------------------------------------------------ */


PRIVATE void add_light(double x, double z, double radius, int r, int g, int b) {
    if (v3.lightStack->count >= VIEW3D_MAX_LIGHTS || radius <= 0.0) return;

    /* Ignore lights that cannot reach the 32x32 grid around the camera. */
    double cx = v3.light.originX + LG_TILES * 0.5;
    double cz = v3.light.originZ + LG_TILES * 0.5;

    if (fabs(x - cx) > LG_TILES * 0.5 + radius + 1.0) return;
    if (fabs(z - cz) > LG_TILES * 0.5 + radius + 1.0) return;

    M7Light* l = &v3.lightStack->items[v3.lightStack->count++];

    l->x = x;
    l->z = z;
    l->radius = radius;
    l->invRadius = 1.0 / radius;
    l->r = r;
    l->g = g;
    l->b = b;
}


/*
 * Glow colour for a hostile mob, taken from the dominant colour of its sprite.
 *
 * The palettes are the four color_get4() shades each renderer draws itself with
 * (see zombie_render, slime_render, airwizard_render), so the glow a mob casts
 * is made of the pixels you see on it: a level-1 zombie glows a dark green, a
 * level-3 one grey, the wizard a dull red. hurtTime is ignored on purpose, since
 * a mob flashing white should not flash a white light across the cave.
 */
PRIVATE boolean hostile_mob_glow(Entity* e, int* outR, int* outG, int* outB) {
    int col = 0;

    switch (e->type) {
        case ENTITY_ZOMBIE: {
            int lvl = ((Zombie*) e)->lvl;

            if (lvl == 2)      col = color_get4(-1, 100, 522, 050);
            else if (lvl == 3) col = color_get4(-1, 111, 444, 050);
            else if (lvl == 4) col = color_get4(-1, 000, 111, 020);
            else               col = color_get4(-1, 10, 252, 050);
            break;
        }
        case ENTITY_SLIME: {
            int lvl = ((Slime*) e)->lvl;

            if (lvl == 2)      col = color_get4(-1, 100, 522, 555);
            else if (lvl == 3) col = color_get4(-1, 111, 444, 555);
            else if (lvl == 4) col = color_get4(-1, 000, 111, 224);
            else               col = color_get4(-1, 10, 252, 555);
            break;
        }
        case ENTITY_AIRWIZARD:
            col = color_get4(-1, 100, 500, 555);   /* body */
            break;
        default:
            return false;
    }

    /*
     * Which of the four 8-bit palette slots above is the body colour?
     *
     * Not always the last one. Rendering the sprites and counting pixels (see
     * the note in hostile_mob_glow's caller) gives:
     *
     *   zombie lvl1  #172e17 67%  slot 2
     *   slime  lvl1  #8ed38e 64%  slot 2
     *   airwizard    #271010 67%  slot 2
     *
     * Slot 2 is the body for all three. For the slime the last slot is 555, the
     * near-white highlight on its back, and using it made the slime glow white
     * instead of green. So read slot 2, not slot 3.
     */
    int idx = (col >> 16) & 255;

    if (idx >= 255) return false;

    uint32_t rgb = tex3d_pal_rgb[idx];
    int r = (int) ((rgb >> 16) & 255u);
    int g = (int) ((rgb >> 8) & 255u);
    int b = (int) (rgb & 255u);

    /*
     * Keep the hue, lift the floor.
     *
     * A level-4 zombie is nearly black (#383838, luminance 56), and glowing in
     * that colour is indistinguishable from not glowing, while the whole point
     * is to see the thing coming. Scaling the colour up until some brightness is
     * left keeps the hue as drawn (the level-4 zombie still reads as a dark grey
     * silhouette) and makes the pool of light around it visible.
     */
    int lum = (r * 299 + g * 587 + b * 114) / 1000;

    if (lum > 0 && lum < 110) {
        r = r * 110 / lum;
        g = g * 110 / lum;
        b = b * 110 / lum;

        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
    }

    *outR = r;
    *outG = g;
    *outB = b;
    return true;
}


PRIVATE void collect_lights(Level* level, Player* player) {
    lightgrid_begin(&v3.light, (int) floor(v3.cam.x), (int) floor(v3.cam.z));
    v3.lightStack->count = 0;

    /* Player torch first: carrying a lantern in the glove extends it. */
    int plr = player->mob.entity.get_light_radius(&player->mob.entity);
    double torchR = plr > 2 ? (double) plr + 1.5 : 4.6;

    /*
     * Daylight and the sky need no torch, and a bare hand lights nothing at night
     * either, as in the flat game. A lantern in the hand does, and it shows from
     * dusk on: by day the world is already as bright as light gets.
     */
    if (level->depth >= 0 && plr <= 2) torchR = 0.0;

    if (torchR > 0.0) {
        /* Held slightly ahead of the eyes, like POTC's hand torch. */
        double tx = v3.cam.x + v3.cam.sin * 0.35;
        double tz = v3.cam.z - v3.cam.cos * 0.35;
        double flicker = 0.96 + 0.04 * fastmath_sin((double) tile_tickCount * 0.45);

        add_light(tx, tz, torchR,
                  (int) (255.0 * flicker),
                  (int) (222.0 * flicker),
                  (int) (178.0 * flicker));
    }

    /* Entity lights (lanterns, sparks) take priority over lava tiles. */
    for_each(Entity*, e, level->entities) {

        if (e->removed || instanceof(e, ENTITY_PLAYER)) continue;

        if (instanceof(e, ENTITY_GLOWWORM)) {
            /*
             * The flat game flickers a glowworm's light by drawing a new radius every
             * frame (0, 1 or, rarely, 2 units), which here would strobe a whole
             * tree. The 3D light breathes slowly around the same size instead,
             * in the soft yellow-green of the sprite, a fifth short of full as
             * its intensity reduce says.
             */
            Mob* worm = (Mob*) e;
            double radius = 1.7 + 0.35 * fastmath_sin(worm->tickTime * 0.11 + e->x * 0.47 + e->y * 0.29);

            add_light(e->x / 16.0, e->y / 16.0, radius, 204, 196, 84);
            continue;
        }

        int lr = e->get_light_radius(e);

        if (lr > 0) {
            add_light(e->x / 16.0, e->y / 16.0, lr * 1.15, 255, 208, 136);
        } else if (instanceof(e, ENTITY_SPARK)) {
            add_light(e->x / 16.0, e->y / 16.0, 2.8, 255, 220, 160);
        } else if (level->depth < 0) {
            /*
             * Hostile mobs breathe a little light of their own down here, in the
             * colour of their sprite, so one is visible before it is on top of
             * you. 3D mode only: the 2D cave is lit evenly.
             *
             * Deliberately faint (radius 3.4 blocks, colour at 62%) so it reads
             * as a glow in the dark and not as a lantern. A mob carrying a real
             * light takes the branch above and is unaffected.
             */
            int mr, mg, mb;

            if (hostile_mob_glow(e, &mr, &mg, &mb)) {
                add_light(e->x / 16.0, e->y / 16.0, 3.4,
                          mr * 62 / 100, mg * 62 / 100, mb * 62 / 100);
            }
        }
    }

    /*
     * Ore veins glow very faintly, in the colour of the metal they carry.
     *
     * Fainter than the mobs on purpose: a shorter radius, and the colour at 20%
     * instead of 62%. A vein is worth finding by its own light when the torch
     * sweeps a cave, but it must not out-shine a zombie or a lantern.
     *
     * Checkerboard like lava below: veins are scattered over the cave, so at
     * half density the cost stays bounded however many are nearby.
     */
    if (level->depth < 0) {
        int orr = LG_TILES / 2 + 3;
        int ocx = (int) floor(v3.cam.x);
        int ocz = (int) floor(v3.cam.z);

        for (int z = ocz - orr; z <= ocz + orr; ++z) {
            for (int x = ocx - orr; x <= ocx + orr; ++x) {
                TileId id = tile_at(level, x, z);

                if (id != TILE_IRON_ORE && id != TILE_GOLD_ORE && id != TILE_GEM_ORE) continue;
                if (((x ^ z) & 1) == 0) continue;

                /*
                 * The colour OreTile.render() tints the nuggets with.
                 *
                 * Normalised by luminance instead of scaled by a flat
                 * percentage, because the three metals are not equally bright:
                 * gold's yellow is far stronger than iron's brown, and gem
                 * purple brighter still. A flat scale made a gem vein glow
                 * harder than a zombie, which is backwards. So the hue is kept
                 * and the total light is pinned to the same low value for all
                 * three.
                 */
                int dropCol = tile_tiles[id]->add.ore.toDrop->color;
                /* Item colours are packed ABGR, so the palette index the
                 * mineral tint uses is the second byte. Byte 0 is the alpha and
                 * reads 255, which resolves to transparent: reading the wrong
                 * byte made the ore glow black, that is, not at all. */
                uint32_t rgb = tex3d_pal_rgb[(dropCol >> 8) & 255];
                int r = (int) ((rgb >> 16) & 255u);
                int g = (int) ((rgb >> 8) & 255u);
                int b = (int) (rgb & 255u);
                int lum = (r * 299 + g * 587 + b * 114) / 1000;

                if (lum < 1) lum = 1;

                /* Target 16 of 255, a fifth of a level-4 zombie's lifted 68,
                 * so a vein is visibly dimmer than any hostile mob in the
                 * cave. */
                int tr = r * 16 / lum;
                int tg = g * 16 / lum;
                int tb = b * 16 / lum;

                if (tr > 255) tr = 255;
                if (tg > 255) tg = 255;
                if (tb > 255) tb = 255;

                add_light(x + 0.5, z + 0.5, 2.0, tr, tg, tb);
            }
        }
    }

    /*
     * Lava is not collected as lamps.
     *
     * It used to be, one light per lava tile on a checkerboard. That cannot work
     * on the lava level, where the lava is not a pond but the floor: a lit tile
     * on every other cell of a visible room is hundreds of candidates against a
     * budget of VIEW3D_MAX_LIGHTS, so the array filled up in whichever part of
     * the room was scanned first and the glow ended on a hard circular seam,
     * with the lit floor stopping dead in an arc. Raising or lowering the scan
     * radius only moved the arc.
     *
     * build_light_grid() already walks every sample point around the camera, so
     * it asks each point whether lava is within reach and adds the glow there.
     * That runs per sample instead of per light, so a sea of lava costs nothing
     * and the whole lit area is covered without a seam.
     */
}


PRIVATE void build_light_grid(Level* level) {
    double baseR, baseG, baseB;

    if (level->depth < 0) {
        /* Deeper caves are darker; faint cool ambient keeps shapes readable. */
        int depthScale = clamp_int(-level->depth, 1, 3);
        int amb = 14 - depthScale * 3;  /* 11, 8, 5 out of 255 */

        baseR = (double) amb * 4.0;
        baseG = (double) (amb + 1) * 4.0;
        baseB = (double) (amb + 4) * 4.0;
    } else if (level->depth > 0) {
        baseR = 225.0 * 4.0;
        baseG = 232.0 * 4.0;
        baseB = 255.0 * 4.0;
    } else {
        baseR = 255.0 * 4.0;
        baseG = 255.0 * 4.0;
        baseB = 255.0 * 4.0;
    }

    /* Above ground the base is the light of the sky, which the hour takes away from. */
    if (level->depth >= 0) {
        baseR = baseR * view3d_ambientR / 255.0;
        baseG = baseG * view3d_ambientG / 255.0;
        baseB = baseB * view3d_ambientB / 255.0;
    }

    for (int gz = 0; gz < LG_DIM; ++gz) {
        double wz = v3.light.originZ + (gz + 0.5) * 0.5;

        for (int gx = 0; gx < LG_DIM; ++gx) {
            double wx = v3.light.originX + (gx + 0.5) * 0.5;
            double ar = baseR, ag = baseG, ab = baseB;
            double f_lava;

            for (int i = 0; i < v3.lightStack->count; ++i) {
                const M7Light* l = &v3.lightStack->items[i];
                double dx = wx - l->x;
                double dz = wz - l->z;

                if (fabs(dx) >= l->radius || fabs(dz) >= l->radius) continue;

                double d = sqrt(dx * dx + dz * dz);

                if (d >= l->radius) continue;

                double f = 1.0 - d * l->invRadius;

                f = f * f * (1.15 - 0.15 * f);  /* bright core, soft edge */
                ar += f * l->r * 4.0;
                ag += f * l->g * 4.0;
                ab += f * l->b * 4.0;
            }

            /*
             * Lava glow, evaluated per sample point.
             *
             * The lava level's floor is lava, so it lights itself. A light per
             * tile was wrong twice: it exhausted the light budget and it left a
             * circular edge where the scan stopped. Each sample looks for lava
             * within LAVA_REACH blocks and takes the strongest contribution it
             * sees, with no budget and no radius seam, so a room full of lava
             * reads as a room full of lava, brightest where the lava is closest.
             */
            if (level->depth < 0) {
                double bestLava = 0.0;

                for (int lz = -2; lz <= 2; ++lz) {
                    for (int lx = -2; lx <= 2; ++lx) {
                        int tx = (int) floor(wx) + lx;
                        int tz = (int) floor(wz) + lz;

                        if (tile_at(level, tx, tz) != TILE_LAVA) continue;

                        /* Distance to the nearest point of that tile. */
                        double dx = wx - (tx + 0.5);
                        double dz = wz - (tz + 0.5);
                        double d = sqrt(dx * dx + dz * dz);
                        double f = 1.0 - d / 3.6;

                        if (f > bestLava) bestLava = f;
                    }
                }

                if (bestLava > 0.0) {
                    double flicker = 0.92 + 0.08 * fastmath_sin((double) tile_tickCount * 0.21);

                    f_lava = bestLava * bestLava * (1.15 - 0.15 * bestLava);
                    ar += f_lava * 255.0 * flicker * 4.0;
                    ag += f_lava * 112.0 * flicker * 4.0;
                    ab += f_lava * 32.0 * flicker * 4.0;
                }
            }

            int idx = gx + gz * LG_DIM;

            v3.light.r[idx] = (unsigned short) clamp_int((int) ar, 0, 1020);
            v3.light.g[idx] = (unsigned short) clamp_int((int) ag, 0, 1020);
            v3.light.b[idx] = (unsigned short) clamp_int((int) ab, 0, 1020);
        }
    }
}


/*
 * Bilinear light sample at world (wx, wz), returned as 0..256 multipliers.
 *
 * Kept as the reference implementation. The post-process uses the row-based
 * form below, which produces the same numbers without re-deriving the lattice
 * cell for every pixel.
 */
PRIVATE void sample_light_ref(double wx, double wz, int* outR, int* outG, int* outB) {
    double fx = (wx - v3.light.originX) * 2.0 - 0.5;
    double fz = (wz - v3.light.originZ) * 2.0 - 0.5;

    fx = clamp_double(fx, 0.0, (double) (LG_DIM - 1) - 1e-4);
    fz = clamp_double(fz, 0.0, (double) (LG_DIM - 1) - 1e-4);

    int x0 = (int) fx;
    int z0 = (int) fz;
    int tx = (int) ((fx - x0) * 256.0);
    int tz = (int) ((fz - z0) * 256.0);
    int itx = 256 - tx;
    int itz = 256 - tz;

    int i00 = x0 + z0 * LG_DIM;
    int i10 = i00 + 1;
    int i01 = i00 + LG_DIM;
    int i11 = i01 + 1;

    int w00 = itx * itz;
    int w10 = tx * itz;
    int w01 = itx * tz;
    int w11 = tx * tz;

    /* Weights sum to 256*256 = 2^16 and grid values are 4x, 0..1020, so
     * dividing by 4 * 65536 = 2^18 gives exact 0..255 light multipliers. */
    *outR = (v3.light.r[i00] * w00 + v3.light.r[i10] * w10 + v3.light.r[i01] * w01 + v3.light.r[i11] * w11) >> 18;
    *outG = (v3.light.g[i00] * w00 + v3.light.g[i10] * w10 + v3.light.g[i01] * w01 + v3.light.g[i11] * w11) >> 18;
    *outB = (v3.light.b[i00] * w00 + v3.light.b[i10] * w10 + v3.light.b[i01] * w01 + v3.light.b[i11] * w11) >> 18;
}


/* --- walls (port of POTC Bitmap3D.renderWall, watertight corners) ------ */


/*
 * Camera-space coordinates (r, d) of map corner (vx, vz), computed once per
 * frame so every unclipped face sharing a corner gets bit-identical screen X.
 */
PRIVATE const View3dVert* project_vert(int vx, int vz) {
    int ix = vx - vertOrgX;
    int iz = vz - vertOrgZ;

    if (!vertCache || ix < 0 || ix >= VIEW3D_VERT_DIM || iz < 0 || iz >= VIEW3D_VERT_DIM) {
        STATIC View3dVert fallback;

        fallback.r = (vx - v3.cam.x) * v3.cam.cos + (vz - v3.cam.z) * v3.cam.sin;
        fallback.d = (vx - v3.cam.x) * v3.cam.sin - (vz - v3.cam.z) * v3.cam.cos;
        fallback.valid = true;
        return &fallback;
    }

    View3dVert* v = &vertCache[ix + iz * VIEW3D_VERT_DIM];

    if (!v->valid) {
        double dx = vx - v3.cam.x;
        double dz = vz - v3.cam.z;

        v->r = dx * v3.cam.cos + dz * v3.cam.sin;
        v->d = dx * v3.cam.sin - dz * v3.cam.cos;
        v->valid = true;
    }

    return v;
}


PRIVATE void reset_vert_cache(void) {
    vertOrgX = (int) floor(v3.cam.x) - (VIEW3D_WALL_RADIUS + 2);
    vertOrgZ = (int) floor(v3.cam.z) - (VIEW3D_WALL_RADIUS + 2);

    if (vertCache) memset(vertCache, 0, VIEW3D_VERT_DIM * VIEW3D_VERT_DIM * sizeof(View3dVert));
}


PRIVATE uint32_t flash_color(uint32_t c, int flash) {
    if (flash <= 0) return c;

    int r = (int) ((c >> 16) & 255u);
    int g = (int) ((c >> 8) & 255u);
    int b = (int) (c & 255u);

    r += (255 - r) * flash / 255;
    g += (255 - g) * flash / 255;
    b += (255 - b) * flash / 255;
    return VIEW3D_RGB(r, g, b);
}


/*
 * Horizontal textured quad at world height `y` over [x0,x1] x [z0,z1],
 * double-sided and z-tested (mountain top platforms, tree leaf pads).
 */
PRIVATE void render_horizontal_quad(double x0, double z0, double x1, double z1,
                                    double y, const uint32_t* tex,
                                    int aboveShade, int belowShade, int flash) {
    double px[8] = {x0, x1, x1, x0};
    double pz[8] = {z0, z0, z1, z1};
    double pr[8], pd[8];
    double qr[8], qd[8];
    int nq = 0;

    for (int i = 0; i < 4; ++i) {
        pr[i] = (px[i] - v3.cam.x) * v3.cam.cos + (pz[i] - v3.cam.z) * v3.cam.sin;
        pd[i] = (px[i] - v3.cam.x) * v3.cam.sin - (pz[i] - v3.cam.z) * v3.cam.cos;
    }

    /* Sutherland-Hodgman clip of the 4-corner pad against d >= VIEW3D_NEAR. */
    for (int i = 0; i < 4; ++i) {
        int j = (i + 1) & 3;
        boolean inI = pd[i] >= VIEW3D_NEAR;
        boolean inJ = pd[j] >= VIEW3D_NEAR;

        if (inI) {
            qr[nq] = pr[i];
            qd[nq] = pd[i];
            ++nq;
        }

        if (inI != inJ) {
            double t = (VIEW3D_NEAR - pd[i]) / (pd[j] - pd[i]);

            qr[nq] = pr[i] + (pr[j] - pr[i]) * t;
            qd[nq] = VIEW3D_NEAR;
            ++nq;
        }
    }

    if (nq < 3) return;

    double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
    double h = (y - v3.cam.y) * v3.cam.fov;

    for (int i = 0; i < nq; ++i) {
        double sx = v3.cam.xCenter + qr[i] / qd[i] * v3.cam.fov;
        double sy = v3.cam.yCenter - h / qd[i];

        if (sx < minX) minX = sx;
        if (sx > maxX) maxX = sx;
        if (sy < minY) minY = sy;
        if (sy > maxY) maxY = sy;
    }

    int ix0 = clamp_int((int) ceil(minX - 0.5), 0, VIEW3D_W);
    int ix1 = clamp_int((int) ceil(maxX - 0.5), 0, VIEW3D_W);
    int iy0 = clamp_int((int) ceil(minY - 0.5), 0, VIEW3D_H);
    int iy1 = clamp_int((int) ceil(maxY - 0.5), 0, VIEW3D_H);
    double invW = TEX3D_TEX_SIZE / (x1 - x0);
    double invD = TEX3D_TEX_SIZE / (z1 - z0);
    int shade = y < v3.cam.y ? aboveShade : belowShade;

    for (int sy = iy0; sy < iy1; ++sy) {
        double yd = (sy + 0.5 - v3.cam.yCenter) / v3.cam.fov;

        if (fabs(yd) < 1e-6) continue;

        double d = -(y - v3.cam.y) / yd;

        if (d < VIEW3D_NEAR || d >= VIEW3D_VIEW_DIST) continue;

        for (int sx = ix0; sx < ix1; ++sx) {
            int idx = sx + sy * VIEW3D_W;
            float z = v3.fb.depth[idx];

            if (z >= 0.0f && d >= z) continue;

            double xd = (sx + 0.5 - v3.cam.xCenter) / v3.cam.fov;
            double wx = v3.cam.x + d * (v3.cam.sin + xd * v3.cam.cos);
            double wz = v3.cam.z + d * (xd * v3.cam.sin - v3.cam.cos);

            if (wx < x0 || wx >= x1 || wz < z0 || wz >= z1) continue;

            int tu = clamp_int((int) ((wx - x0) * invW), 0, TEX3D_TEX_SIZE - 1);
            int tv = clamp_int((int) ((wz - z0) * invD), 0, TEX3D_TEX_SIZE - 1);
            uint32_t c = tex[tu + tv * TEX3D_TEX_SIZE];

            if (c == TEX3D_TRANSPARENT) continue;

            c = flash_color(c, flash);
            v3.fb.tex[idx] = shade == 100 ? c : scale_color(c, shade, 100);
            v3.fb.depth[idx] = (float) d;
        }
    }
}


/* Camera-space vertex for arbitrary 3D triangles (cloud domes & billows). */
typedef struct View3dCV {
    double r, d, h;
    double u, v;
    double shade;   /* 0..255 directional/ambient factor */
} View3dCV;


PRIVATE View3dCV make_cv(double wx, double wy, double wz, double u, double v, double shade) {
    View3dCV c;
    double dx = wx - v3.cam.x;
    double dz = wz - v3.cam.z;

    c.r = dx * v3.cam.cos + dz * v3.cam.sin;
    c.d = dx * v3.cam.sin - dz * v3.cam.cos;
    c.h = wy - v3.cam.y;
    c.u = u;
    c.v = v;
    c.shade = shade;
    return c;
}


PRIVATE View3dCV lerp_cv(const View3dCV* a, const View3dCV* b, double t) {
    View3dCV c;

    c.r = a->r + (b->r - a->r) * t;
    c.d = VIEW3D_NEAR;
    c.h = a->h + (b->h - a->h) * t;
    c.u = a->u + (b->u - a->u) * t;
    c.v = a->v + (b->v - a->v) * t;
    c.shade = a->shade + (b->shade - a->shade) * t;
    return c;
}


/*
 * Perspective-correct 3D triangle with near-plane clipping, tolerant
 * shared-edge coverage (no cracks between sub-triangles) and smooth
 * per-vertex shade interpolation. UVs are in texels (wrapped 0..15).
 */
PRIVATE void render_tri_clipped(const View3dCV* p0, const View3dCV* p1, const View3dCV* p2,
                                const uint32_t* tex, boolean wrapTex) {
    double sx[3] = {
        v3.cam.xCenter + p0->r / p0->d * v3.cam.fov,
        v3.cam.xCenter + p1->r / p1->d * v3.cam.fov,
        v3.cam.xCenter + p2->r / p2->d * v3.cam.fov
    };
    double sy[3] = {
        v3.cam.yCenter - p0->h / p0->d * v3.cam.fov,
        v3.cam.yCenter - p1->h / p1->d * v3.cam.fov,
        v3.cam.yCenter - p2->h / p2->d * v3.cam.fov
    };
    const View3dCV* v[3] = {p0, p1, p2};

    double area = (sx[1] - sx[0]) * (sy[2] - sy[0])
                - (sy[1] - sy[0]) * (sx[2] - sx[0]);

    if (fabs(area) < 1e-7) return;

    if (area < 0.0) {
        double tsx = sx[1]; sx[1] = sx[2]; sx[2] = tsx;
        double tsy = sy[1]; sy[1] = sy[2]; sy[2] = tsy;
        const View3dCV* tv = v[1]; v[1] = v[2]; v[2] = tv;
        area = -area;
    }

    double minX = sx[0], maxX = sx[0], minY = sy[0], maxY = sy[0];

    for (int i = 1; i < 3; ++i) {
        if (sx[i] < minX) minX = sx[i];
        if (sx[i] > maxX) maxX = sx[i];
        if (sy[i] < minY) minY = sy[i];
        if (sy[i] > maxY) maxY = sy[i];
    }

    int ix0 = clamp_int((int) ceil(minX - 0.5), 0, VIEW3D_W);
    int ix1 = clamp_int((int) ceil(maxX - 0.5) + 1, 0, VIEW3D_W);
    int iy0 = clamp_int((int) ceil(minY - 0.5), 0, VIEW3D_H);
    int iy1 = clamp_int((int) ceil(maxY - 0.5) + 1, 0, VIEW3D_H);

    if (ix0 >= ix1 || iy0 >= iy1) return;

    double invArea = 1.0 / area;
    double iz0 = 1.0 / v[0]->d;
    double iz1 = 1.0 / v[1]->d;
    double iz2 = 1.0 / v[2]->d;
    double u0 = v[0]->u * iz0, u1 = v[1]->u * iz1, u2 = v[2]->u * iz2;
    double w0 = v[0]->v * iz0, w1 = v[1]->v * iz1, w2 = v[2]->v * iz2;
    double s0 = v[0]->shade * iz0, s1 = v[1]->shade * iz1, s2 = v[2]->shade * iz2;

    /* Edge coefficients: e_i(x, y) = A_i * x + B_i * y + C_i */
    double a0 = sy[1] - sy[2], b0 = sx[2] - sx[1], c0 = -(a0 * sx[2] + b0 * sy[2]);
    double a1 = sy[2] - sy[0], b1 = sx[0] - sx[2], c1 = -(a1 * sx[0] + b1 * sy[0]);
    double a2 = sy[0] - sy[1], b2 = sx[1] - sx[0], c2 = -(a2 * sx[1] + b2 * sy[1]);
    double eps = 1e-7 * (fabs(area) + 1.0);

    for (int y = iy0; y < iy1; ++y) {
        double py = y + 0.5;
        int row = y * VIEW3D_W;

        for (int x = ix0; x < ix1; ++x) {
            double px = x + 0.5;
            double e0 = a0 * px + b0 * py + c0;
            double e1 = a1 * px + b1 * py + c1;
            double e2 = a2 * px + b2 * py + c2;

            if (e0 < -eps || e1 < -eps || e2 < -eps) continue;

            e0 = (e0 < 0.0 ? 0.0 : e0) * invArea;
            e1 = (e1 < 0.0 ? 0.0 : e1) * invArea;
            e2 = (e2 < 0.0 ? 0.0 : e2) * invArea;

            double iz = e0 * iz0 + e1 * iz1 + e2 * iz2;

            if (!(iz > 1.0 / VIEW3D_FAR)) continue;

            float depth = (float) (1.0 / iz);
            int idx = row + x;
            float z = v3.fb.depth[idx];

            if (z >= 0.0f && depth >= z) continue;

            double invIz = 1.0 / iz;
            double u = (e0 * u0 + e1 * u1 + e2 * u2) * invIz;
            double vv = (e0 * w0 + e1 * w1 + e2 * w2) * invIz;
            int tu, tv;

            if (wrapTex) {
                tu = ((int) floor(u)) & (TEX3D_TEX_SIZE - 1);
                tv = ((int) floor(vv)) & (TEX3D_TEX_SIZE - 1);
            } else {
                tu = clamp_int((int) floor(u), 0, TEX3D_TEX_SIZE - 1);
                tv = clamp_int((int) floor(vv), 0, TEX3D_TEX_SIZE - 1);
            }

            uint32_t c = tex[tu + tv * TEX3D_TEX_SIZE];

            if (c == TEX3D_TRANSPARENT) continue;

            int shade = clamp_int((int) ((e0 * s0 + e1 * s1 + e2 * s2) * invIz), 0, 255);

            v3.fb.tex[idx] = scale_color(c, shade, 255);
            v3.fb.depth[idx] = depth;
        }
    }
}


PRIVATE void render_tri_3d(const View3dCV* v0, const View3dCV* v1, const View3dCV* v2,
                           const uint32_t* tex, boolean wrapTex) {
    View3dCV in[3] = {*v0, *v1, *v2};
    View3dCV out[4];
    int nin = 3;
    int nout = 0;

    for (int i = 0; i < nin; ++i) {
        const View3dCV* a = &in[i];
        const View3dCV* b = &in[(i + 1) % nin];
        boolean inA = a->d >= VIEW3D_NEAR;
        boolean inB = b->d >= VIEW3D_NEAR;

        if (inA) out[nout++] = *a;
        if (inA != inB) {
            double t = (VIEW3D_NEAR - a->d) / (b->d - a->d);
            out[nout++] = lerp_cv(a, b, t);
        }
    }

    if (nout < 3) return;

    render_tri_clipped(&out[0], &out[1], &out[2], tex, wrapTex);
    if (nout == 4) {
        render_tri_clipped(&out[0], &out[2], &out[3], tex, wrapTex);
    }
}


PRIVATE void render_wall(double x0, double z0, double x1, double z1,
                         double yTop, double yBot,
                         const uint32_t* tex,
                         int shadeNum, int shadeDen, int crackStage,
                         boolean fullHeight, boolean worldV) {
    const View3dVert* v0 = project_vert((int) x0, (int) z0);
    const View3dVert* v1 = project_vert((int) x1, (int) z1);

    /* Clip only the screen-X span against d = 1e-4 (depth and U below are
     * analytic ray/plane intersections, so no depth distortion is introduced
     * and grazing walls behind one corner never flip winding). */
    const double clipD = 1e-4;
    double r0 = v0->r, d0 = v0->d;
    double r1 = v1->r, d1 = v1->d;

    if (d0 < clipD && d1 < clipD) return;

    if (d0 < clipD) {
        double t = (clipD - d0) / (d1 - d0);
        r0 += (r1 - r0) * t;
        d0 = clipD;
    }

    if (d1 < clipD) {
        double t = (clipD - d1) / (d0 - d1);
        r1 += (r0 - r1) * t;
        d1 = clipD;
    }

    double sx0 = v3.cam.xCenter + r0 / d0 * v3.cam.fov;
    double sx1 = v3.cam.xCenter + r1 / d1 * v3.cam.fov;

    /* Back-face cull: visible faces are wound screen-left -> screen-right. */
    if (!(sx1 > sx0)) return;
    if (sx1 <= 0.0 || sx0 >= (double) VIEW3D_W) return;

    int ix0 = clamp_int((int) ceil(sx0 - 0.5), 0, VIEW3D_W);
    int ix1 = clamp_int((int) ceil(sx1 - 0.5), 0, VIEW3D_W);

    if (ix0 >= ix1) return;

    /* Underground walls always span [0,1], so per-column zWall culling is
     * exact there; stepped surface terraces must test per-pixel zBuf so a
     * low foothill never hides taller terraces behind it. */
    boolean cullCol = fullHeight && v3.frameLevel->depth < 0;

    /* Every block face lies on an integer grid line x = k or z = k, so each
     * column's forward depth and texel U come from the exact ray/plane
     * intersection. Column ownership still comes from the shared-vertex
     * projection above, so adjacent faces never leave a crack. */
    boolean onX = x0 == x1;
    double plane = onX ? x0 : z0;
    double uStart = onX ? z0 : x0;
    double uScale = onX ? (z1 > z0 ? TEX3D_TEX_SIZE : -TEX3D_TEX_SIZE)
                        : (x1 > x0 ? TEX3D_TEX_SIZE : -TEX3D_TEX_SIZE);
    double topH = (yTop - v3.cam.y) * v3.cam.fov;
    double botH = (yBot - v3.cam.y) * v3.cam.fov;
    const byte* cracks = crackStage > 0 ? tex3d_crack_tex[crackStage - 1] : null;
    boolean grounded = yBot <= 0.0;
    uint32_t stoneLip = tex3d_pal_rgb[GETCOLOR(v3.frameLevel->depth <= -2 ? 223 : 333)];

    for (int x = ix0; x < ix1; ++x) {
        double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
        double rx = v3.cam.sin + xd * v3.cam.cos;
        double rz = -v3.cam.cos + xd * v3.cam.sin;
        double t = onX ? (plane - v3.cam.x) / rx : (plane - v3.cam.z) / rz;

        if (!(t > VIEW3D_NEAR)) t = VIEW3D_NEAR;
        if (t > VIEW3D_FAR) t = VIEW3D_FAR;

        float depth = (float) t;

        if (cullCol && depth >= v3.zWall[x]) continue;

        double hit = onX ? v3.cam.z + t * rz : v3.cam.x + t * rx;
        double u = (hit - uStart) * uScale;
        int tx = ((int) floor(u)) & (TEX3D_TEX_SIZE - 1);

        double iz = 1.0 / t;
        double syT = v3.cam.yCenter - topH * iz;
        double syB = v3.cam.yCenter - botH * iz;
        int iy0 = clamp_int((int) ceil(syT - 0.5), 0, VIEW3D_H);
        int iy1 = clamp_int((int) ceil(syB - 0.5), 0, VIEW3D_H);

        if (iy0 >= iy1) {
            if (cullCol) v3.zWall[x] = depth;
            continue;
        }

        double vScale = TEX3D_TEX_SIZE / (syB - syT);

        for (int y = iy0; y < iy1; ++y) {
            int idx = x + y * VIEW3D_W;
            float z = v3.fb.depth[idx];

            if (z >= 0.0f && depth >= z) continue;

            int ty;
            boolean crease = false;

            if (worldV) {
                /* World-locked V (16 texels per block from the top edge):
                 * rows 0..4 = Minicraft bright rim, rows 5..14 = tiled rock
                 * interior, bottom 1/16 block = dirt footing on ground or
                 * darkened contact crease on a terrace step. */
                double yd = (y + 0.5 - v3.cam.yCenter) / v3.cam.fov;
                double wy = v3.cam.y - t * yd;
                int ivTop = (int) floor((yTop - wy) * TEX3D_TEX_SIZE);
                int ivBot = (int) floor((wy - yBot) * TEX3D_TEX_SIZE);

                if (ivTop < 5) {
                    ty = clamp_int(ivTop, 0, 4);
                } else if (ivBot <= 0 && grounded) {
                    ty = TEX3D_TEX_SIZE - 1;
                } else {
                    ty = 5 + (ivTop % 10);
                    crease = ivBot <= 0;
                }
            } else {
                ty = clamp_int((int) ((y + 0.5 - syT) * vScale), 0, TEX3D_TEX_SIZE - 1);
            }

            int tIdx = tx + ty * TEX3D_TEX_SIZE;
            uint32_t c = tex[tIdx];

            /* Rock-on-rock terrace steps get a grey stone crest instead of
             * the brown dirt lip used where mountains meet open ground. */
            if (worldV && !grounded && ty == 0) c = stoneLip;

            if (cracks && cracks[tIdx]) {
                c = scale_color(c, 255 - cracks[tIdx], 255);
            }

            c = scale_color(c, shadeNum, shadeDen);
            if (crease) c = scale_color(c, 72, 100);

            v3.fb.tex[idx] = c;
            v3.fb.depth[idx] = depth;
        }

        if (cullCol) v3.zWall[x] = depth;
    }
}


PRIVATE void render_walls(Level* level) {
    int cx = (int) floor(v3.cam.x);
    int cz = (int) floor(v3.cam.z);
    boolean cave = level->depth < 0;
    double maxD2 = cave ? (double) VIEW3D_WALL_RADIUS * VIEW3D_WALL_RADIUS : 35.0 * 35.0;
    STATIC const int nx[4] = {0, 1, 0, -1};
    STATIC const int nz[4] = {-1, 0, 1, 0};
    STATIC const int openDirMap[4] = {1, 3, 0, 2};

    for (int x = 0; x < VIEW3D_W; ++x) {
        v3.zWall[x] = VIEW3D_FAR;
    }

    for (int z = cz - VIEW3D_WALL_RADIUS; z <= cz + VIEW3D_WALL_RADIUS; ++z) {
        for (int x = cx - VIEW3D_WALL_RADIUS; x <= cx + VIEW3D_WALL_RADIUS; ++x) {
            /*
             * Ask the *visible* world. Physically the map stops at its edge and
             * tex3d_tile_id() answers TILE_ROCK past it, which is right for
             * collision and wrong here.
             *
             * The surface is ringed by open sea, so past the edge there is no
             * land at all. Reading the physical id made every tile beyond the
             * border "a rock wall": height 0, so its risers were skipped
             * (H <= nH), but its horizontal terrace platform was still emitted
             * at y = 0, a flat rock slab at water level drawn with the below-eye
             * shade over the whole ocean beyond the map. That slab was the grey,
             * non-animated band the sea showed past the map edge. With the
             * visual id the outside is TILE_WATER, which is not a wall, so
             * nothing is emitted there and the real water floor shows through.
             */
            TileId id = tex3d_vis_tile_id(level, x, z);

            if (!is_wall_id(id)) continue;

            double mx = x + 0.5 - v3.cam.x;
            double mz = z + 0.5 - v3.cam.z;

            if (mx * mx + mz * mz > maxD2) continue;

            double fwd = mx * v3.cam.sin - mz * v3.cam.cos;

            if (fwd < -1.6) continue;
            /* Beyond ~28 blocks surface fog is already 100% horizon. */
            if (!cave && fwd > 31.5) continue;

            float H = world3d_mountain_height(level, x, z);
            int crack = wall_crack_stage(level, id, x, z);

            for (int d = 0; d < 4; ++d) {
                int nX = x + nx[d];
                int nZ = z + nz[d];
                TileId nid = tex3d_tile_id(level, nX, nZ);
                /*
                 * Solid to the geometry, whether or not it draws faces. An
                 * ore neighbour keeps its full height here; otherwise the
                 * stone beside a vein would pour a wall down past it.
                 */
                boolean nSolid = is_solid_block_id(nid);
                float nH = nSolid ? world3d_mountain_height(level, nX, nZ) : 0.0f;

                if (H <= nH + 1e-4f) continue;

                double yBot = nSolid ? (double) nH : 0.0;
                const uint32_t* tex = tex3d_wall_texture(level, x, z, id, openDirMap[d]);

                /* Wound screen-left -> screen-right from the open/lower side:
                 * 0:S=(0,+1), 1:E=(+1,0), 2:N=(0,-1), 3:W=(-1,0) */
                switch (d) {
                    case 0: /* openDir 1 (north neighbor): N face */
                        render_wall(x + 1, z, x, z, H, yBot, tex, 82, 100, crack, true, !cave);
                        break;
                    case 1: /* openDir 3 (east neighbor): E face */
                        render_wall(x + 1, z + 1, x + 1, z, H, yBot, tex, 100, 100, crack, true, !cave);
                        break;
                    case 2: /* openDir 0 (south neighbor): S face */
                        render_wall(x, z + 1, x + 1, z + 1, H, yBot, tex, 82, 100, crack, true, !cave);
                        break;
                    default: /* openDir 2 (west neighbor): W face */
                        render_wall(x, z, x, z + 1, H, yBot, tex, 100, 100, crack, true, !cave);
                        break;
                }
            }

            /* Visible horizontal terrace platform (below eye height). Tops
             * above eye height are fully sealed by their own risers/walls. */
            if (!cave && (double) H < v3.cam.y - 1e-4) {
                const uint32_t* topTex = tex3d_floor_texture(level, x, z, id);

                render_horizontal_quad(x, z, x + 1.0, z + 1.0, H, topTex, 100, 62, 0);
            }
        }
    }
}


/* --- volumetric 3D cloud islands (sky level) --------------------------- */


#define WORLD3D_CLOUD_RADIUS 16

PRIVATE double cloud_sun_shade(const Level* level, double wx, double wz, double h) {
    double nx, ny, nz;

    world3d_cloud_normal(level, wx, wz, &nx, &ny, &nz);

    /* Directional moonlight from up/north-west with enough range to read
     * each dome's curvature, plus soft valley occlusion between neighbouring
     * puffs where the surface dips below 0.10 blocks. */
    double diff = nx * -0.44 + ny * 0.76 + nz * -0.48;
    double ao = clamp_double((0.10 - h) * 110.0, 0.0, 18.0);

    return clamp_double(118.0 + 142.0 * diff - ao, 138.0, 255.0);
}


PRIVATE void render_cloud_dome_tile(Level* level, int tx, int tz, int n,
                                    const uint32_t* tex) {
    double step = 1.0 / n;
    double hx[WORLD3D_CLOUD_SUBDIV + 1][WORLD3D_CLOUD_SUBDIV + 1];
    double sh[WORLD3D_CLOUD_SUBDIV + 1][WORLD3D_CLOUD_SUBDIV + 1];

    for (int j = 0; j <= n; ++j) {
        for (int i = 0; i <= n; ++i) {
            double wx = tx + i * step;
            double wz = tz + j * step;

            hx[i][j] = world3d_cloud_height(level, wx, wz);
            sh[i][j] = cloud_sun_shade(level, wx, wz, hx[i][j]);
        }
    }

    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            double x0 = tx + i * step, x1 = x0 + step;
            double z0 = tz + j * step, z1 = z0 + step;
            View3dCV c00 = make_cv(x0, hx[i][j],         z0, x0 * 16.0, z0 * 16.0, sh[i][j]);
            View3dCV c10 = make_cv(x1, hx[i + 1][j],     z0, x1 * 16.0, z0 * 16.0, sh[i + 1][j]);
            View3dCV c01 = make_cv(x0, hx[i][j + 1],     z1, x0 * 16.0, z1 * 16.0, sh[i][j + 1]);
            View3dCV c11 = make_cv(x1, hx[i + 1][j + 1], z1, x1 * 16.0, z1 * 16.0, sh[i + 1][j + 1]);

            render_tri_3d(&c00, &c10, &c11, tex, true);
            render_tri_3d(&c00, &c11, &c01, tex, true);
        }
    }
}


/* Corner fan at an open skirt endpoint V (cells around V in cyclic order:
 * C=our cloud, O=our void neighbour, P=V+(out+away)/2, Q=V+(away-out)/2):
 *   P cloud           -> 45 deg toward -away (meets P's skirt over O)
 *   P void,  Q void   -> 90 deg toward +away (meets our own C|Q skirt over P)
 *   P void,  Q cloud  ->  0 deg (straight rim continues seamlessly into Q)
 * Returned as signed degrees relative to +away. */
PRIVATE int skirt_fan_degrees(const Level* level, double vx, double vz,
                              double outX, double outZ, double awayX, double awayZ) {
    int px = (int) floor(vx + (outX + awayX) * 0.5);
    int pz = (int) floor(vz + (outZ + awayZ) * 0.5);
    int qx = (int) floor(vx + (awayX - outX) * 0.5);
    int qz = (int) floor(vz + (awayZ - outZ) * 0.5);

    if (world3d_is_cloud_mass(level, px, pz)) return -45;
    if (!world3d_is_cloud_mass(level, qx, qz)) return 90;
    return 0;
}


PRIVATE void render_cloud_skirt(Level* level, int tx, int tz, int dir,
                                const uint32_t* tex) {
    /* Edge start (ax,az) -> (bx,bz) and outward unit normal (ox,oz). */
    double ax = tx, az = tz, bx = tx, bz = tz, ox = 0.0, oz = 0.0;
    double sunMul;

    switch (dir) {
        case 0: az = tz;     bz = tz;     bx = tx + 1; oz = -1.0; sunMul = 1.04; break;
        case 1: ax = tx + 1; bx = tx + 1; bz = tz + 1; ox =  1.0; sunMul = 0.96; break;
        case 2: ax = tx + 1; az = tz + 1; bx = tx; bz = tz + 1; oz = 1.0; sunMul = 0.95; break;
        default: bz = tz + 1; ox = -1.0; sunMul = 1.03; break;
    }

    double lenX = bx - ax, lenZ = bz - az;
    int degA = skirt_fan_degrees(level, ax, az, ox, oz, -lenX, -lenZ);
    int degB = skirt_fan_degrees(level, bx, bz, ox, oz,  lenX,  lenZ);
    int fanA = abs(degA) / 22;   /* |45| -> 2 segments, 90 -> 4 segments */
    int fanB = abs(degB) / 22;
    const int segs = 8;
    int total = fanA + segs + fanB;
    double rotA = degA * (M_PI / 180.0);
    double rotB = degB * (M_PI / 180.0);

    /* Rounded 3D cotton-roll cross-section. Band 0 tucks just under the dome
     * edge; band 1 rolls outward and slightly UP (cotton shoulder) so the rim
     * reads as a plump 3D lip from above as well as from below. */
    STATIC const double bandSh[7] = {238.0, 255.0, 252.0, 232.0, 210.0, 190.0, 174.0};

    View3dCV prev[7];
    boolean havePrev = false;

    for (int k = 0; k <= total; ++k) {
        double ex, ez, nox = ox, noz = oz, tc;
        double tanAX = -lenX, tanAZ = -lenZ;
        double tanBX =  lenX, tanBZ =  lenZ;

        if (k < fanA) {
            double ang = rotA * (double) (fanA - k) / (double) fanA;
            double cs = fastmath_cos(ang), sn = fastmath_sin(ang);

            /* Outward normal and tangent are orthonormal: exact planar sweep
             * by signed degA around the endpoint. */
            nox = ox * cs + tanAX * sn;
            noz = oz * cs + tanAZ * sn;
            ex = ax;
            ez = az;
            tc = 0.0;
        } else if (k <= fanA + segs) {
            tc = (double) (k - fanA) / (double) segs;
            ex = ax + lenX * tc;
            ez = az + lenZ * tc;
        } else {
            double ang = rotB * (double) (k - fanA - segs) / (double) fanB;
            double cs = fastmath_cos(ang), sn = fastmath_sin(ang);

            nox = ox * cs + tanBX * sn;
            noz = oz * cs + tanBZ * sn;
            ex = bx;
            ez = bz;
            tc = 1.0;
        }

        double bTop, bMid, bBot;
        double lobe = 0.5 - 0.5 * fastmath_cos(2.0 * M_PI * tc * 4.0);
        double domeY = world3d_cloud_height(level, ex, ez);

        world3d_cloud_billow((int) ax, (int) az, (int) bx, (int) bz, tc,
                           &bTop, &bMid, &bBot);

        double offs[7] = {-0.04, 0.03 + bTop * 0.6 + 0.05 * lobe, bMid + 0.10,
                          bMid + 0.12, bBot + 0.08, 0.02, -0.05};
        double innerY = world3d_cloud_height(level, ex - nox * 0.04, ez - noz * 0.04);
        View3dCV cur[7];

        for (int b = 0; b < 7; ++b) {
            double wx = ex + nox * offs[b];
            double wz = ez + noz * offs[b];
            double wy;

            switch (b) {
                case 0:  wy = innerY - 0.004; break;
                case 1:  wy = domeY + 0.035 + 0.02 * lobe; break;
                case 2:  wy = domeY * 0.50 - 0.01 + 0.05 * lobe; break;
                case 3:  wy = domeY * 0.25 - 0.15 + 0.03 * lobe; break;
                case 4:  wy = -0.32; break;
                case 5:  wy = -0.46; break;
                default: wy = WORLD3D_CLOUD_KEEL_Y; break;
            }

            cur[b] = make_cv(wx, wy, wz, tc * 16.0, -wy * 16.0, bandSh[b] * sunMul);
        }

        if (havePrev) {
            for (int b = 0; b < 6; ++b) {
                render_tri_3d(&prev[b], &cur[b], &cur[b + 1], tex, true);
                render_tri_3d(&prev[b], &cur[b + 1], &prev[b + 1], tex, true);
            }
        }

        for (int b = 0; b < 7; ++b) prev[b] = cur[b];
        havePrev = true;
    }
}


/* Soften flat 2D blotches of the native cloud tile slightly so directional
 * dome/skirt shading carries the 3D volume while keeping native pixel detail. */
PRIVATE void build_soft_cloud_tex(const uint32_t* src, uint32_t* dst, int blendPct) {
    unsigned long sr = 0, sg = 0, sb = 0;

    for (int i = 0; i < TEX3D_TEX_SIZE * TEX3D_TEX_SIZE; ++i) {
        sr += (src[i] >> 16) & 255u;
        sg += (src[i] >> 8) & 255u;
        sb += src[i] & 255u;
    }

    uint32_t avg = VIEW3D_RGB((int) (sr >> 8), (int) (sg >> 8), (int) (sb >> 8));
    int ar = (int) ((avg >> 16) & 255u);
    int ag = (int) ((avg >> 8) & 255u);
    int ab = (int) (avg & 255u);

    for (int i = 0; i < TEX3D_TEX_SIZE * TEX3D_TEX_SIZE; ++i) {
        int r = (int) ((src[i] >> 16) & 255u);
        int g = (int) ((src[i] >> 8) & 255u);
        int b = (int) (src[i] & 255u);

        r += (ar - r) * blendPct / 100;
        g += (ag - g) * blendPct / 100;
        b += (ab - b) * blendPct / 100;
        dst[i] = VIEW3D_RGB(r, g, b);
    }
}


PRIVATE void render_cloud_volume(Level* level) {
    if (level->depth <= 0) return;

    int cx = (int) floor(v3.cam.x);
    int cz = (int) floor(v3.cam.z);
    STATIC const Level* cachedLevel = null;
    STATIC uint32_t domeTex[TEX3D_TEX_SIZE * TEX3D_TEX_SIZE];
    STATIC uint32_t skirtTex[TEX3D_TEX_SIZE * TEX3D_TEX_SIZE];

    if (cachedLevel != level) {
        build_soft_cloud_tex(tex3d_floor_texture(level, 0, 0, TILE_CLOUD), domeTex, 55);
        build_soft_cloud_tex(tex3d_interior_texture(level, TILE_CLOUD), skirtTex, 45);
        cachedLevel = level;
    }

    const uint32_t* puffTex = skirtTex;
    boolean drawKeel = v3.cam.y < -0.1;
    STATIC const int nx[4] = {0, 1, 0, -1};
    STATIC const int nz[4] = {-1, 0, 1, 0};

    for (int z = cz - WORLD3D_CLOUD_RADIUS; z <= cz + WORLD3D_CLOUD_RADIUS; ++z) {
        for (int x = cx - WORLD3D_CLOUD_RADIUS; x <= cx + WORLD3D_CLOUD_RADIUS; ++x) {
            if (!world3d_is_cloud_mass(level, x, z)) continue;

            double mx = x + 0.5 - v3.cam.x;
            double mz = z + 0.5 - v3.cam.z;
            double d2 = mx * mx + mz * mz;

            if (d2 > (WORLD3D_CLOUD_RADIUS + 1.0) * (WORLD3D_CLOUD_RADIUS + 1.0)) continue;

            double fwd = mx * v3.cam.sin - mz * v3.cam.cos;

            if (fwd < -1.5 || fwd > WORLD3D_CLOUD_RADIUS + 1.5) continue;

            const uint32_t* topTex = domeTex;
            int n = d2 < 25.0 ? WORLD3D_CLOUD_SUBDIV : (d2 < 90.0 ? 4 : (d2 < 180.0 ? 2 : 1));

            render_cloud_dome_tile(level, x, z, n, topTex);

            for (int d = 0; d < 4; ++d) {
                if (tex3d_tile_id(level, x + nx[d], z + nz[d]) == TILE_INFINITE_FALL) {
                    render_cloud_skirt(level, x, z, d, puffTex);
                }
            }

            if (drawKeel) {
                render_horizontal_quad(x, z, x + 1.0, z + 1.0, WORLD3D_CLOUD_KEEL_Y, puffTex, 58, 58, 0);
            }
        }
    }
}


/* --- irregular vaulted 3D cave ceilings (underground) ------------------ */


#define VIEW3D_CAVE_CEIL_RADIUS 24
#define VIEW3D_CAVE_CEIL_SUBDIV 4

PRIVATE double cave_ceiling_shade(const Level* level, double wx, double wz, double h) {
    double nx, ny, nz;

    world3d_cave_ceiling_normal(level, wx, wz, &nx, &ny, &nz);

    /* Raking light from below (torch / lava level) across the downward-facing
     * rock bellies, with mild cavity darkening in high vault pockets. */
    double diff = (-ny) * 0.72 + nx * 0.34 + nz * 0.32;
    double cav = clamp_double((h - 1.03) * 130.0, 0.0, 22.0);

    return clamp_double(96.0 + 155.0 * diff - cav, 115.0, 240.0);
}


/*
 * Snapshot of a texture the renderer means to keep using.
 *
 * texture3d hands out one of a few rotating work slots, so a pointer it
 * returns is only good until the next request. Anything held across other
 * texture requests has to be copied first; a 16x16 RGB tile is 1 KB, which is
 * a fair price for not needing a megabyte of cache.
 */
STATIC uint32_t heldTex[TEX3D_TEX_PIXELS];

PRIVATE const uint32_t* hold_texture(const uint32_t* src) {
    memcpy(heldTex, src, sizeof(heldTex));
    return heldTex;
}


PRIVATE void render_cave_ceiling(Level* level) {
    if (level->depth >= 0) return;

    int cx = (int) floor(v3.cam.x);
    int cz = (int) floor(v3.cam.z);
    const uint32_t* ctex = hold_texture(
        tex3d_interior_texture(level, level->depth <= -2 ? TILE_HARD_ROCK : TILE_ROCK));

    for (int z = cz - VIEW3D_CAVE_CEIL_RADIUS; z <= cz + VIEW3D_CAVE_CEIL_RADIUS; ++z) {
        for (int x = cx - VIEW3D_CAVE_CEIL_RADIUS; x <= cx + VIEW3D_CAVE_CEIL_RADIUS; ++x) {
            /* A stone column is solid to the roof. A vein is not: it is a
             * sprite in front of the wall, so the ceiling closes over it the
             * same way it closes over open floor. */
            if (is_solid_block_id(tex3d_tile_id(level, x, z))) continue;

            double mx = x + 0.5 - v3.cam.x;
            double mz = z + 0.5 - v3.cam.z;
            double d2 = mx * mx + mz * mz;

            if (d2 > (VIEW3D_CAVE_CEIL_RADIUS + 1.0) * (VIEW3D_CAVE_CEIL_RADIUS + 1.0)) continue;
            if (mx * v3.cam.sin - mz * v3.cam.cos < -1.5) continue;

            int n = d2 < 16.0 ? VIEW3D_CAVE_CEIL_SUBDIV : (d2 < 64.0 ? 2 : 1);
            double step = 1.0 / n;
            double hx[VIEW3D_CAVE_CEIL_SUBDIV + 1][VIEW3D_CAVE_CEIL_SUBDIV + 1];
            double sh[VIEW3D_CAVE_CEIL_SUBDIV + 1][VIEW3D_CAVE_CEIL_SUBDIV + 1];

            for (int j = 0; j <= n; ++j) {
                for (int i = 0; i <= n; ++i) {
                    double wx = x + i * step;
                    double wz = z + j * step;

                    hx[i][j] = world3d_cave_ceiling_height(level, wx, wz);
                    sh[i][j] = cave_ceiling_shade(level, wx, wz, hx[i][j]);
                }
            }

            for (int j = 0; j < n; ++j) {
                for (int i = 0; i < n; ++i) {
                    double x0 = x + i * step, x1 = x0 + step;
                    double z0 = z + j * step, z1 = z0 + step;
                    View3dCV c00 = make_cv(x0, hx[i][j],         z0, x0 * 16.0, z0 * 16.0, sh[i][j]);
                    View3dCV c10 = make_cv(x1, hx[i + 1][j],     z0, x1 * 16.0, z0 * 16.0, sh[i + 1][j]);
                    View3dCV c01 = make_cv(x0, hx[i][j + 1],     z1, x0 * 16.0, z1 * 16.0, sh[i][j + 1]);
                    View3dCV c11 = make_cv(x1, hx[i + 1][j + 1], z1, x1 * 16.0, z1 * 16.0, sh[i + 1][j + 1]);

                    render_tri_3d(&c00, &c10, &c11, ctex, true);
                    render_tri_3d(&c00, &c11, &c01, ctex, true);
                }
            }
        }
    }
}


/* Pass 2: 0.28-block sunken bank lips around water, lava and pits. These
 * test the per-pixel z-buffer and never touch zWall, so taller walls and
 * billboards behind a shoreline still draw above the lip. */
PRIVATE void render_banks(Level* level) {
    int cx = (int) floor(v3.cam.x);
    int cz = (int) floor(v3.cam.z);
    double maxD2 = (double) VIEW3D_WALL_RADIUS * VIEW3D_WALL_RADIUS;
    STATIC const int nx[4] = {0, 1, 0, -1};
    STATIC const int nz[4] = {-1, 0, 1, 0};

    for (int z = cz - VIEW3D_WALL_RADIUS; z <= cz + VIEW3D_WALL_RADIUS; ++z) {
        for (int x = cx - VIEW3D_WALL_RADIUS; x <= cx + VIEW3D_WALL_RADIUS; ++x) {
            TileId id = tex3d_vis_tile_id(level, x, z);

            if (!is_sunken_id(id)) continue;
            if (id == TILE_INFINITE_FALL && level->depth > 0) continue;

            double mx = x + 0.5 - v3.cam.x;
            double mz = z + 0.5 - v3.cam.z;

            if (mx * mx + mz * mz > maxD2) continue;
            if (mx * v3.cam.sin - mz * v3.cam.cos < -1.6) continue;

            for (int d = 0; d < 4; ++d) {
                /*
                 * The neighbour probe asks the *visual* world, not the physical
                 * one.
                 *
                 * Physically the map stops at its edge and tex3d_tile_id()
                 * reports TILE_ROCK for everything outside. That is right for
                 * collision, and it used to be what this probe read. But the
                 * world the player sees is ringed by open sea, so a water tile
                 * at the rim looked like it had a rock shore one step east and
                 * the pass drew a sunken dirt lip around the whole edge of the
                 * ocean, plus a matching strip down the map border. Reading the
                 * visual id makes rim water report water on all four sides, so
                 * it gets no lip, like any other open water.
                 */
                TileId nid = tex3d_vis_tile_id(level, x + nx[d], z + nz[d]);

                if (is_solid_block_id(nid) || is_sunken_id(nid)) continue;

                TileId soil = TILE_DIRT;

                if (nid == TILE_SAND || nid == TILE_CACTUS || nid == TILE_CACTUS_SAPLING) {
                    soil = TILE_SAND;
                } else if (level->depth < 0 && nid != TILE_GRASS && nid != TILE_TREE
                           && nid != TILE_FLOWER && nid != TILE_TUSSOCK && nid != TILE_TREE_SAPLING) {
                    soil = level->depth <= -2 ? TILE_HARD_ROCK : TILE_ROCK;
                }

                const uint32_t* btex = tex3d_interior_texture(level, soil);

                switch (d) {
                    case 0:
                        render_wall(x, z, x + 1, z, 0.0, -VIEW3D_SUNK, btex, 70, 100, 0, false, false);
                        break;
                    case 1:
                        render_wall(x + 1, z, x + 1, z + 1, 0.0, -VIEW3D_SUNK, btex, 70, 100, 0, false, false);
                        break;
                    case 2:
                        render_wall(x + 1, z + 1, x, z + 1, 0.0, -VIEW3D_SUNK, btex, 70, 100, 0, false, false);
                        break;
                    default:
                        render_wall(x, z + 1, x, z, 0.0, -VIEW3D_SUNK, btex, 70, 100, 0, false, false);
                        break;
                }
            }
        }
    }
}


/* --- floor and ceiling casting (port of POTC Bitmap3D.renderFloor) ----- */


PRIVATE void sample_floor_texel(Level* level, double xd, double yd, float* outD,
                                uint32_t* outC, boolean* outWater) {
    double d = v3.cam.y / yd;
    double rayX = v3.cam.sin + xd * v3.cam.cos;
    double rayZ = -v3.cam.cos + xd * v3.cam.sin;
    double wx = v3.cam.x + d * rayX;
    double wz = v3.cam.z + d * rayZ;
    int tx = (int) floor(wx);
    int tz = (int) floor(wz);
    /* Visual lookup: past the map edge the surface reads as open sea. */
    TileId id = tex3d_vis_tile_id(level, tx, tz);

    if (is_sunken_id(id)) {
        double d2 = (v3.cam.y + VIEW3D_SUNK) / yd;
        double wx2 = v3.cam.x + d2 * rayX;
        double wz2 = v3.cam.z + d2 * rayZ;
        int tx2 = (int) floor(wx2);
        int tz2 = (int) floor(wz2);
        TileId id2 = tex3d_vis_tile_id(level, tx2, tz2);

        if (is_sunken_id(id2)) {
            d = d2;
            wx = wx2;
            wz = wz2;
            tx = tx2;
            tz = tz2;
            id = id2;
        }
    }

    int shade = 100;

    if (id == TILE_GRASS || id == TILE_FLOWER || id == TILE_TUSSOCK) {
        /* Gentle per-tile variation breaks up repeating 16x16 grass. */
        shade = 94 + (int) (tex3d_hash2(tx, tz, 61u) % 13u);
    }

    const uint32_t* tex = tex3d_floor_texture(level, tx, tz, id);
    int u = (int) floor((wx - tx) * TEX3D_TEX_SIZE) & (TEX3D_TEX_SIZE - 1);
    int v = (int) floor((wz - tz) * TEX3D_TEX_SIZE) & (TEX3D_TEX_SIZE - 1);
    uint32_t c = tex[u + v * TEX3D_TEX_SIZE];

    *outD = (float) d;
    *outC = shade == 100 ? c : scale_color(c, shade, 100);

    /* The fog pass needs to know what it is looking through: water at a
     * distance keeps its own blue instead of dissolving into the sky. */
    if (outWater) *outWater = (id == TILE_WATER);
}


PRIVATE void render_floors(Level* level) {
    boolean hasCeiling = level->depth < 0;
    const uint32_t* ctex = hasCeiling
                         ? hold_texture(tex3d_interior_texture(level, level->depth <= -2 ? TILE_HARD_ROCK : TILE_ROCK))
                         : null;

    for (int y = 0; y < VIEW3D_H; ++y) {
        double yd = (y + 0.5 - v3.cam.yCenter) / v3.cam.fov;
        int row = y * VIEW3D_W;

        if (yd > 1e-5) {
            double baseD = v3.cam.y / yd;

            if (baseD >= VIEW3D_VIEW_DIST) {
                /*
                 * Past the wall range there are no more faces to draw. In a
                 * cave that is the black far plane. On the surface it used to
                 * be open sky, but the sea has to reach the horizon and
                 * stopping the floor at 24 blocks left a pale band of sky
                 * between the near water and the horizon, which read as the
                 * water turning grey and stopping.
                 *
                 * So the surface floor keeps going to the far plane. The fog
                 * pass above turns anything that far into a flat wash, and for
                 * water that wash is its own marine blue, so the sea runs to the
                 * horizon unbroken.
                 */
                for (int x = 0; x < VIEW3D_W; ++x) {
                    int idx = row + x;

                    if (v3.fb.depth[idx] <= baseD) continue;

                    if (hasCeiling) {
                        v3.fb.depth[idx] = (float) VIEW3D_VIEW_DIST;
                        v3.fb.tex[idx] = 0;
                        continue;
                    }

                    /* Surface: keep casting the floor out to the horizon. */
                    double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
                    float d;
                    uint32_t c;
                    boolean water = false;

                    sample_floor_texel(level, xd, yd, &d, &c, &water);

                    if (d >= (float) VIEW3D_FAR * 0.9f) {
                        v3.fb.depth[idx] = -1.0f;
                        continue;
                    }

                    v3.fb.depth[idx] = d;
                    v3.fb.tex[idx] = c | (water ? FB_FLAG_WATER : 0u);
                }
                continue;
            }

            for (int x = 0; x < VIEW3D_W; ++x) {
                int idx = row + x;

                if (v3.fb.depth[idx] <= baseD) continue;

                double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
                double wx = v3.cam.x + baseD * (v3.cam.sin + xd * v3.cam.cos);
                double wz = v3.cam.z + baseD * (xd * v3.cam.sin - v3.cam.cos);
                int tx = (int) floor(wx);
                int tz = (int) floor(wz);
                /*
                 * Visual id, not physical. Past the map edge the physical world
                 * answers TILE_ROCK, which is right for collisions and led this
                 * scan to treat the surround as solid ground: the sky island got
                 * a flat rock sea around it at y = 0, painted with the far-away
                 * rock texture, so standing at the rim showed a solid dark blue
                 * slab where the open sky should be. Visually the surround is
                 * TILE_INFINITE_FALL on the sky level, TILE_WATER on the surface
                 * and TILE_ROCK underground, which is what the three branches
                 * below expect.
                 */
                TileId id = tex3d_vis_tile_id(level, tx, tz);

                /* The void around the sky island opens onto sky below too,
                 * but never erase a 3D cloud skirt hanging below y = 0 (its
                 * depth is greater than the y = 0 plane distance baseD). */
                if (id == TILE_INFINITE_FALL && level->depth > 0) {
                    if (v3.fb.depth[idx] >= VIEW3D_FAR * 0.5f || v3.fb.depth[idx] < 0.0f) {
                        v3.fb.depth[idx] = -1.0f;
                    }
                    continue;
                }

                /* Near sky-island clouds are drawn as a closed 3D volume;
                 * a flat y=0 sheet here would slice through the dipped rims
                 * and hanging billow skirts. */
                if (level->depth > 0 && (id == TILE_CLOUD || id == TILE_CLOUD_CACTUS)) {
                    int cdx = tx - (int) floor(v3.cam.x);
                    int cdz = tz - (int) floor(v3.cam.z);

                    if (cdx * cdx + cdz * cdz <= (WORLD3D_CLOUD_RADIUS + 1) * (WORLD3D_CLOUD_RADIUS + 1)) {
                        if (v3.fb.depth[idx] >= VIEW3D_FAR * 0.5f) {
                            /* Sub-pixel clip/edge fallback: never leave an
                             * untouched VIEW3D_FAR texel inside the cloud mass. */
                            float d;
                            uint32_t c;
                            boolean water = false;

                            sample_floor_texel(level, xd, yd, &d, &c, &water);
                            v3.fb.depth[idx] = d;
                            v3.fb.tex[idx] = c;
                        }
                        continue;
                    }
                }

                float d;
                uint32_t c;
                boolean water;

                sample_floor_texel(level, xd, yd, &d, &c, &water);

                if (d >= (float) VIEW3D_VIEW_DIST) {
                    /*
                     * Beyond the wall range. A cave ends at the far plane.
                     * Open-surface water does NOT: the sea ring has to reach
                     * the horizon, so keep the water texel and let the fog
                     * pass wash it out. Dropping it to sky here put a pale
                     * sky band between the near water and the horizon.
                     */
                    if (hasCeiling) {
                        v3.fb.depth[idx] = (float) VIEW3D_VIEW_DIST;
                        v3.fb.tex[idx] = 0;
                        continue;
                    }

                    if (water) {
                        v3.fb.depth[idx] = d;
                        v3.fb.tex[idx] = c | FB_FLAG_WATER;
                    } else {
                        v3.fb.depth[idx] = -1.0f;
                    }
                    continue;
                }

                if (v3.fb.depth[idx] <= d) continue;

                v3.fb.depth[idx] = d;
                /* High byte flags open water for the fog pass; colours are
                 * 24-bit, so nothing else reads it. */
                v3.fb.tex[idx] = c | (water ? FB_FLAG_WATER : 0u);
            }
        } else if (yd < -1e-5) {
            if (!hasCeiling) {
                /* Open sky above the horizon, but never erase a wall or
                 * bank lip that already reached into these rows. */
                for (int x = 0; x < VIEW3D_W; ++x) {
                    if (v3.fb.depth[row + x] >= VIEW3D_FAR * 0.5f) {
                        v3.fb.depth[row + x] = -1.0f;
                    }
                }
                continue;
            }

            double ceilD = (WORLD3D_CAVE_WALL_H - v3.cam.y) / (-yd);

            for (int x = 0; x < VIEW3D_W; ++x) {
                int idx = row + x;

                if (v3.fb.depth[idx] <= ceilD) continue;

                if (ceilD >= VIEW3D_VIEW_DIST) {
                    v3.fb.depth[idx] = (float) VIEW3D_VIEW_DIST;
                    v3.fb.tex[idx] = 0;
                    continue;
                }

                double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
                double wx = v3.cam.x + ceilD * v3.cam.sin + ceilD * xd * v3.cam.cos;
                double wz = v3.cam.z - ceilD * v3.cam.cos + ceilD * xd * v3.cam.sin;
                int tx = (int) floor(wx);
                int tz = (int) floor(wz);
                int u = (int) floor((wx - tx) * TEX3D_TEX_SIZE) & (TEX3D_TEX_SIZE - 1);
                int v = (int) floor((wz - tz) * TEX3D_TEX_SIZE) & (TEX3D_TEX_SIZE - 1);
                uint32_t flatC = scale_color(ctex[u + v * TEX3D_TEX_SIZE], 72, 100);
                int cdx = tx - (int) floor(v3.cam.x);
                int cdz = tz - (int) floor(v3.cam.z);

                if (cdx * cdx + cdz * cdz <= (VIEW3D_CAVE_CEIL_RADIUS + 1) * (VIEW3D_CAVE_CEIL_RADIUS + 1)) {
                    if (v3.fb.depth[idx] >= VIEW3D_FAR * 0.5f) {
                        /* Sub-pixel edge fallback only: never slice the 3D
                         * vaulted ceiling with a flat y = 1 plane. */
                        v3.fb.depth[idx] = (float) ceilD;
                        v3.fb.tex[idx] = flatC;
                    }
                    continue;
                }

                v3.fb.depth[idx] = (float) ceilD;
                v3.fb.tex[idx] = flatC;
            }
        } else {
            /* Exact horizon row. */
            for (int x = 0; x < VIEW3D_W; ++x) {
                int idx = row + x;

                if (v3.fb.depth[idx] >= VIEW3D_FAR * 0.5f) {
                    if (hasCeiling) {
                        v3.fb.depth[idx] = (float) VIEW3D_VIEW_DIST;
                        v3.fb.tex[idx] = 0;
                    } else {
                        v3.fb.depth[idx] = -1.0f;
                    }
                }
            }
        }
    }
}


/* --- sprites: billboards and crossed quads ----------------------------- */


/*
 * Rasterises one vertical quad from scratch-screen texels. Unlike walls,
 * sprite quads are double-sided (endpoints are swapped if seen from behind)
 * and test the full per-pixel z-buffer so sunken floors and wall edges
 * occlude them correctly. `flash` blends opaque texels toward white (0..255).
 */
PRIVATE void render_sprite_quad(double x0, double z0, double x1, double z1,
                                double yBot, double yTop,
                                int su0, int sv0, int su1, int sv1,
                                int flash) {
    double r0 = (x0 - v3.cam.x) * v3.cam.cos + (z0 - v3.cam.z) * v3.cam.sin;
    double d0 = (x0 - v3.cam.x) * v3.cam.sin - (z0 - v3.cam.z) * v3.cam.cos;
    double r1 = (x1 - v3.cam.x) * v3.cam.cos + (z1 - v3.cam.z) * v3.cam.sin;
    double d1 = (x1 - v3.cam.x) * v3.cam.sin - (z1 - v3.cam.z) * v3.cam.cos;
    double tw = su1 - su0;
    double th = sv1 - sv0;
    double u0 = 0.0;
    double u1 = tw;

    if (tw <= 0.0 || th <= 0.0) return;
    if (d0 < VIEW3D_NEAR && d1 < VIEW3D_NEAR) return;

    if (d0 < VIEW3D_NEAR) {
        double t = (VIEW3D_NEAR - d0) / (d1 - d0);
        r0 += (r1 - r0) * t;
        u0 += (u1 - u0) * t;
        d0 = VIEW3D_NEAR;
    }

    if (d1 < VIEW3D_NEAR) {
        double t = (VIEW3D_NEAR - d1) / (d0 - d1);
        r1 += (r0 - r1) * t;
        u1 += (u0 - u1) * t;
        d1 = VIEW3D_NEAR;
    }

    double sx0 = v3.cam.xCenter + r0 / d0 * v3.cam.fov;
    double sx1 = v3.cam.xCenter + r1 / d1 * v3.cam.fov;

    if (sx1 < sx0) {
        double tmp;
        tmp = sx0; sx0 = sx1; sx1 = tmp;
        tmp = d0; d0 = d1; d1 = tmp;
        tmp = u0; u0 = u1; u1 = tmp;
    }

    if (sx1 - sx0 < 1e-4) return;

    int ix0 = clamp_int((int) ceil(sx0 - 0.5), 0, VIEW3D_W);
    int ix1 = clamp_int((int) ceil(sx1 - 0.5), 0, VIEW3D_W);

    if (ix0 >= ix1) return;

    double invSpan = 1.0 / (sx1 - sx0);
    double invD0 = 1.0 / d0;
    double invD1 = 1.0 / d1;
    double uD0 = u0 * invD0;
    double uD1 = u1 * invD1;
    double topH = (yTop - v3.cam.y) * v3.cam.fov;
    double botH = (yBot - v3.cam.y) * v3.cam.fov;
    const byte* pix = v3.scratch->pixels;

    for (int x = ix0; x < ix1; ++x) {
        double pr = clamp_double((x + 0.5 - sx0) * invSpan, 0.0, 1.0);
        double iz = invD0 + (invD1 - invD0) * pr;

        if (!(iz > 1.0 / VIEW3D_FAR)) continue;

        float depth = (float) (1.0 / iz);

        if (depth < (float) VIEW3D_NEAR) depth = (float) VIEW3D_NEAR;

        double u = (uD0 + (uD1 - uD0) * pr) / iz;
        int su = su0 + clamp_int((int) floor(u), 0, (int) tw - 1);

        double syT = v3.cam.yCenter - topH * iz;
        double syB = v3.cam.yCenter - botH * iz;
        int iy0 = clamp_int((int) ceil(syT - 0.5), 0, VIEW3D_H);
        int iy1 = clamp_int((int) ceil(syB - 0.5), 0, VIEW3D_H);

        if (iy0 >= iy1) continue;

        double vScale = th / (syB - syT);

        for (int y = iy0; y < iy1; ++y) {
            int idx = x + y * VIEW3D_W;
            float z = v3.fb.depth[idx];

            /* Negative zBuf means open sky (infinitely far), not a blocker. */
            if (z >= 0.0f && depth >= z) continue;

            int sv = sv0 + clamp_int((int) ((y + 0.5 - syT) * vScale), 0, (int) th - 1);
            byte p = pix[su + sv * VIEW3D_SCRATCH];

            if (p == 255) continue;

            uint32_t c = tex3d_pal_rgb[p];

            if (flash > 0) {
                int r = (int) ((c >> 16) & 255u);
                int g = (int) ((c >> 8) & 255u);
                int b = (int) (c & 255u);

                r += (255 - r) * flash / 255;
                g += (255 - g) * flash / 255;
                b += (255 - b) * flash / 255;
                c = VIEW3D_RGB(r, g, b);
            }

            v3.fb.tex[idx] = view3d_spriteEmissive ? (c | FB_FLAG_EMISSIVE) : c;
            v3.fb.depth[idx] = depth;
        }
    }
}


/* Camera-facing Y-axis billboard centred at (cx, cz). */
PRIVATE void render_billboard(double cx, double cz, double w,
                              double yBot, double yTop,
                              int su0, int sv0, int su1, int sv1, int flash) {
    double hx = v3.cam.cos * w * 0.5;
    double hz = v3.cam.sin * w * 0.5;

    render_sprite_quad(cx - hx, cz - hz, cx + hx, cz + hz,
                       yBot, yTop, su0, sv0, su1, sv1, flash);
}


/* World-fixed crossed quads: furniture and crops keep volume while strafing. */
PRIVATE void render_crossed(double cx, double cz, double w,
                            double yBot, double yTop,
                            int su0, int sv0, int su1, int sv1, int flash) {
    double h = w * 0.5;

    render_sprite_quad(cx - h, cz - h, cx + h, cz + h,
                       yBot, yTop, su0, sv0, su1, sv1, flash);
    render_sprite_quad(cx - h, cz + h, cx + h, cz - h,
                       yBot, yTop, su0, sv0, su1, sv1, flash);
}


PRIVATE void clear_scratch(void) {
    v3.scratch->clear(v3.scratch, 255);
    v3.scratch->set_offset(v3.scratch, 0, 0);
}


/*
 * Vertical quad sampling a cached 16x16 RGB cutout texture directly
 * (TEX3D_TRANSPARENT = empty). Used for Minicraft's native vegetation tiles.
 */
PRIVATE void render_rgb_quad(double x0, double z0, double x1, double z1,
                             double yBot, double yTop,
                             const uint32_t* tex, int flash) {
    double r0 = (x0 - v3.cam.x) * v3.cam.cos + (z0 - v3.cam.z) * v3.cam.sin;
    double d0 = (x0 - v3.cam.x) * v3.cam.sin - (z0 - v3.cam.z) * v3.cam.cos;
    double r1 = (x1 - v3.cam.x) * v3.cam.cos + (z1 - v3.cam.z) * v3.cam.sin;
    double d1 = (x1 - v3.cam.x) * v3.cam.sin - (z1 - v3.cam.z) * v3.cam.cos;
    double u0 = 0.0;
    double u1 = TEX3D_TEX_SIZE;

    if (d0 < VIEW3D_NEAR && d1 < VIEW3D_NEAR) return;

    if (d0 < VIEW3D_NEAR) {
        double t = (VIEW3D_NEAR - d0) / (d1 - d0);
        r0 += (r1 - r0) * t;
        u0 += (u1 - u0) * t;
        d0 = VIEW3D_NEAR;
    }

    if (d1 < VIEW3D_NEAR) {
        double t = (VIEW3D_NEAR - d1) / (d0 - d1);
        r1 += (r0 - r1) * t;
        u1 += (u0 - u1) * t;
        d1 = VIEW3D_NEAR;
    }

    double sx0 = v3.cam.xCenter + r0 / d0 * v3.cam.fov;
    double sx1 = v3.cam.xCenter + r1 / d1 * v3.cam.fov;

    if (sx1 < sx0) {
        double tmp;
        tmp = sx0; sx0 = sx1; sx1 = tmp;
        tmp = d0; d0 = d1; d1 = tmp;
        tmp = u0; u0 = u1; u1 = tmp;
    }

    if (sx1 - sx0 < 1e-4) return;

    int ix0 = clamp_int((int) ceil(sx0 - 0.5), 0, VIEW3D_W);
    int ix1 = clamp_int((int) ceil(sx1 - 0.5), 0, VIEW3D_W);

    if (ix0 >= ix1) return;

    double invSpan = 1.0 / (sx1 - sx0);
    double invD0 = 1.0 / d0;
    double invD1 = 1.0 / d1;
    double uD0 = u0 * invD0;
    double uD1 = u1 * invD1;
    double topH = (yTop - v3.cam.y) * v3.cam.fov;
    double botH = (yBot - v3.cam.y) * v3.cam.fov;

    for (int x = ix0; x < ix1; ++x) {
        double pr = clamp_double((x + 0.5 - sx0) * invSpan, 0.0, 1.0);
        double iz = invD0 + (invD1 - invD0) * pr;

        if (!(iz > 1.0 / VIEW3D_FAR)) continue;

        float depth = (float) (1.0 / iz);

        if (depth < (float) VIEW3D_NEAR) depth = (float) VIEW3D_NEAR;

        double u = (uD0 + (uD1 - uD0) * pr) / iz;
        int tu = clamp_int((int) floor(u), 0, TEX3D_TEX_SIZE - 1);

        double syT = v3.cam.yCenter - topH * iz;
        double syB = v3.cam.yCenter - botH * iz;
        int iy0 = clamp_int((int) ceil(syT - 0.5), 0, VIEW3D_H);
        int iy1 = clamp_int((int) ceil(syB - 0.5), 0, VIEW3D_H);

        if (iy0 >= iy1) continue;

        double vScale = TEX3D_TEX_SIZE / (syB - syT);

        for (int y = iy0; y < iy1; ++y) {
            int idx = x + y * VIEW3D_W;
            float z = v3.fb.depth[idx];

            if (z >= 0.0f && depth >= z) continue;

            int tv = clamp_int((int) ((y + 0.5 - syT) * vScale), 0, TEX3D_TEX_SIZE - 1);
            uint32_t c = tex[tu + tv * TEX3D_TEX_SIZE];

            if (c == TEX3D_TRANSPARENT) continue;

            v3.fb.tex[idx] = flash_color(c, flash);
            v3.fb.depth[idx] = depth;
        }
    }
}


PRIVATE void render_rgb_billboard(double cx, double cz, double w,
                                  double yBot, double yTop,
                                  const uint32_t* tex, int flash) {
    double hx = v3.cam.cos * w * 0.5;
    double hz = v3.cam.sin * w * 0.5;

    render_rgb_quad(cx - hx, cz - hz, cx + hx, cz + hz, yBot, yTop, tex, flash);
}


PRIVATE void render_rgb_crossed(double cx, double cz, double w,
                                double yBot, double yTop,
                                const uint32_t* tex, int flash) {
    double h = w * 0.5;

    render_rgb_quad(cx - h, cz - h, cx + h, cz + h, yBot, yTop, tex, flash);
    render_rgb_quad(cx - h, cz + h, cx + h, cz - h, yBot, yTop, tex, flash);
}


/*
 * The lowest texel row of a 16x16 cutout that is not transparent, or 0 for an
 * empty texture. Sprites that do not fill their tile (a sapling is an 8x8 in
 * the middle of its 16x16) leave empty rows at the bottom; the caller uses
 * this to stand the visible part on the ground instead of the empty margin.
 */
PRIVATE int texture_lowest_row(const uint32_t* tex) {
    for (int v = TEX3D_TEX_SIZE - 1; v > 0; --v) {
        for (int u = 0; u < TEX3D_TEX_SIZE; ++u) {
            if (tex[u + v * TEX3D_TEX_SIZE] != TEX3D_TRANSPARENT) return v;
        }
    }

    return 0;
}


PRIVATE void draw_vegetation(Level* level, int x, int z, TileId id) {
    const uint32_t* tex = tex3d_vegetation_texture(level, x, z, id);
    double cx = x + 0.5;
    double cz = z + 0.5;

    switch (id) {
        case TILE_TREE: {
            /*
             * One billboard, and only one.
             *
             * Minicraft's tree sprite is a whole tree in 16x16: canopy on top,
             * trunk at the bottom. Drawn as a vertical billboard it gives the
             * silhouette the flat game has, which is what this mode wants.
             *
             * A second draw used to sit here, the same sprite laid flat as a
             * horizontal quad at y = 0.92 as a canopy "roof". The eye sits at
             * y = 0.68, well below that plane, so the quad was always seen from
             * underneath: walking up to a tree, the trunk and canopy painted
             * flat overhead read as a second tree lying on its side, which is
             * what it was. It also drew the trunk into the sky above the canopy,
             * since the sprite's lower rows are bark.
             *
             * A real canopy would need its own art, a ring of leaves around the
             * crown, and the flat game has no such frame. So the roof is gone
             * and the tree is what Minicraft draws: one upright cutout.
             *
             * Width below 1 block keeps a row of trees from fusing into a hedge,
             * and 0.02..1.08 puts the trunk on the ground with headroom above
             * the crown.
             */
            int dmg = level->get_data(level, x, z);
            int flash = dmg > 0 ? clamp_int(dmg * 160 / 20, 40, 160) : 0;

            render_rgb_billboard(cx, cz, 0.96, 0.02, 1.08, tex, flash);

            /*
             * The deep forest of the flat game. Where four trees meet in a
             * 2x2 block, Minicraft swaps the quadrants that touch so that a
             * fifth tree appears to grow in the middle. A cutout upright in
             * 3D cannot share quadrants with its neighbours (see
             * tex3d_vegetation_texture), so the fifth tree is just that: a
             * normal tree planted on the corner the four tiles share.
             *
             * Each block is claimed by one tile, the one whose +x/+z
             * neighbours complete it, so it is drawn once and never twice.
             * It has no damage of its own to flash: it belongs to no tile.
             */
            if (tile_at(level, x + 1, z) == TILE_TREE
                && tile_at(level, x, z + 1) == TILE_TREE
                && tile_at(level, x + 1, z + 1) == TILE_TREE) {
                render_rgb_billboard(x + 1.0, z + 1.0, 0.96, 0.02, 1.08, tex, 0);
            }
            break;
        }
        case TILE_CACTUS:
            render_rgb_billboard(cx, cz, 0.88, 0.0, 1.02, tex, 0);
            break;
        case TILE_CLOUD_CACTUS:
            render_rgb_billboard(cx, cz, 0.88, 0.0, 1.05, tex, 0);
            break;
        case TILE_IRON_ORE:
        case TILE_GOLD_ORE:
        case TILE_GEM_ORE: {
            /*
             * A vein is something you look at, not a block that encloses you, so
             * it is a billboard and not a wall face: the same treatment the
             * trees and the cloud cactus get.
             *
             * The sprite is Minicraft's own, the four 8x8 quadrants
             * OreTile.render() draws in the resource colour, with shade 0 left
             * transparent so whatever is behind the vein shows between the
             * nuggets. That transparency is what keeps it from reading as a
             * picture painted on a slab of stone.
             *
             * The numbers make the vein look like a lump of ore and not a
             * stretched sprite: width 0.86, height 0.0 to 0.74. Height over
             * width is 0.86, the proportion the cloud cactus uses (0.88 wide,
             * 0.0 to 1.02 tall), a clump standing on the floor and not a
             * column. The first version was 0.66 wide by 1.02 tall, nearly twice
             * as tall as wide, and the nuggets came out visibly stretched.
             * Shrinking the height fixes that; widening alone would have made a
             * wall of ore again.
             *
             * The width also stops neighbouring veins merging. Minicraft's ore
             * art fills x 0..15 of its tile, so at a full block a row of veins
             * touches edge to edge. 0.86 leaves a little over a tenth of a block
             * of cave between two of them, which still reads as one formation,
             * and the height stops short of the roof so the vein sits on the
             * floor.
             */
            int dmg = level->get_data(level, x, z);
            int flash = dmg > 0 ? clamp_int(dmg * 160 / 20, 40, 160) : 0;

            render_rgb_billboard(cx, cz, 0.86, 0.0, 0.74, tex, flash);
            break;
        }
        case TILE_TREE_SAPLING:
        case TILE_CACTUS_SAPLING: {
            /*
             * The sapling sprite is 8x8 in the middle of its 16x16 tile, so
             * its lowest visible row is row 9, not 15: with the quad's bottom
             * on the ground the plant hung a third of a quad above it. Drop
             * the quad by the empty rows underneath so the stem stands on the
             * floor.
             */
            const double quadH = 0.55;
            int lowest = texture_lowest_row(tex);
            double yBot = -(double) (TEX3D_TEX_SIZE - 1 - lowest) * quadH / TEX3D_TEX_SIZE;

            render_rgb_crossed(cx, cz, 0.65, yBot, yBot + quadH, tex, 0);
            break;
        }
        case TILE_FLOWER:
            /* Two crossed cards; the texture keeps both flowers on its lower
             * half, so the card's bottom edge is the ground (see
             * tex3d_vegetation_texture). */
            render_rgb_crossed(cx, cz, 0.65, 0.0, 0.40, tex, 0);
            break;
        case TILE_TUSSOCK:
            /* Two crossed cards, a little lower than the flowers: grass, not a
             * plant to reach for. The tufts sit on the lower half of the card. */
            render_rgb_crossed(cx, cz, 0.65, 0.0, 0.36, tex, 0);
            break;
        case TILE_WHEAT: {
            int stage = level->get_data(level, x, z) / 10;

            if (stage > 3) stage = 3;
            render_rgb_crossed(cx, cz, 0.68, 0.0, 0.35 + stage * 0.16, tex, 0);
            break;
        }
        default:
            break;
    }
}


/* Relative facing so mobs show front / back / side to the 3D camera. */
PRIVATE int sprite_facing_for_camera(const Mob* mob) {
    int toCam;
    int cQuad = view3d_facing_dir();

    /* view3d_facing_dir() is where the camera looks; the vector from the mob
     * back to the camera points the opposite way. */
    toCam = cQuad ^ 1;

    int delta = (mob->dir - toCam + 4) & 3;

    switch (delta) {
        case 0: return 0;   /* facing us: front sprite */
        case 2: return 1;   /* facing away: back sprite */
        case 1: return 3;
        default: return 2;
    }
}


/*
 * A dropped item blinks through the last two seconds of its life: the flat
 * game's ItemEntity.render() returns early on alternate six-tick stretches to
 * warn that it is about to go. This view paints the item's icon itself, since
 * it wants the icon without the flat game's drop shadow, so that early return
 * never runs and the item vanished in one frame instead of blinking.
 *
 * The rule is restated here instead of exported from the entity, because this
 * module never reaches into the flat game for a 3D reason.
 */
PRIVATE boolean item_blinking_out(const ItemEntity* ie) {
    if (ie->time < ie->lifeTime - 6 * 20) return false;

    return ie->time / 6 % 2 == 0;
}


/*
 * Entity cutouts are not tight around the art, so a quad whose bottom edge is
 * pinned to the floor hangs the sprite in the air. The zombie's art stops one
 * row above its 16x16 cell, and the old window sampled three more empty rows
 * under that, so the feet stood 0.18 blocks off the ground. Over bare floor the
 * gap looks like unlit ground, but against a lit rock wall it reads as a mob
 * hovering.
 *
 * The windows below are the rows the art actually inks, the union over every
 * facing and walk frame, so the feet land on y = 0. The heights keep the
 * blocks-per-row each sprite was drawn at, except the zombie: it was squeezed
 * 15% vertically relative to its width, and with its feet on the floor that
 * read as a shrunken mob, so it now uses one scale for both axes, 0.86 blocks
 * over the 16 columns it samples, which is 0.75 for its 14 rows.
 */
PRIVATE void draw_entity_sprite(Entity* e) {
    clear_scratch();

    Screen* s = v3.scratch;
    double wx = e->x / 16.0;
    double wz = e->y / 16.0;

    if (entity_is_furniture(e)) {
        s->set_offset(s, e->x - 24, e->y - 28);
        e->render(e, s);
        s->set_offset(s, 0, 0);
        /* art rows 16..31: every furniture cutout ends on row 30, the lantern
         * on 29, inside the 15..33 window that used to be sampled */
        render_crossed(wx, wz, 0.95, 0.0, 0.82, 16, 16, 32, 31, 0);
        return;
    }

    switch (e->type) {
        case ENTITY_ZOMBIE:
        case ENTITY_AIRWIZARD: {
            Mob* mob = (Mob*) e;
            int savedDir = mob->dir;
            boolean wizard = instanceof(e, ENTITY_AIRWIZARD);

            mob->dir = sprite_facing_for_camera(mob);
            s->set_offset(s, e->x - 24, e->y - 28);
            e->render(e, s);
            s->set_offset(s, 0, 0);
            mob->dir = savedDir;

            /* art rows 18..32: 14 rows of the 20 (wizard) and 22 (zombie)
             * sampled before, so the head drops by exactly the empty margin */
            if (wizard) {
                render_billboard(wx, wz, 1.06, 0.15, 0.96, 16, 18, 32, 32, 0);
            } else {
                /* square pixels: the same 0.86/16 blocks per row as per column */
                render_billboard(wx, wz, 0.86, 0.0, 0.75, 16, 18, 32, 32, 0);
            }
            break;
        }
        case ENTITY_SLIME: {
            s->set_offset(s, e->x - 24, e->y - 28);
            e->render(e, s);
            s->set_offset(s, 0, 0);
            /* The slime has two draw states and they do not share a baseline:
             * resting it inks rows 23..31, and while jumping it moves four rows
             * up and stretches, inking 17..27. The window has to hold both, or
             * the jump frame gets its head cut off, so it ends on the resting
             * baseline and starts high enough for the jump. */
            render_billboard(wx, wz, 0.78, 0.0, 0.51, 16, 17, 32, 31, 0);
            break;
        }
        case ENTITY_GLOWWORM: {
            /*
             * One yellow pixel in the middle of its 8x8 sprite (art at 24, 32 of the
             * scratch). Only a three by three window around it is sampled, drawn
             * seven hundredths of a block per texel so that the dot is big enough to see
             * from a few blocks away, and it bobs a little over the grass. It is
             * emissive: the light it gives off would not be enough to light its
             * own pixel to the colour it is drawn in.
             */
            Mob* worm = (Mob*) e;
            double bob = 0.05 * fastmath_sin(worm->tickTime * 0.13 + e->x * 0.31);
            double yb = 0.62 + bob;

            s->set_offset(s, e->x - 24, e->y - 28);
            e->render(e, s);
            s->set_offset(s, 0, 0);

            view3d_spriteEmissive = true;
            render_billboard(wx, wz, 0.21, yb, yb + 0.21, 23, 31, 26, 34, 0);
            view3d_spriteEmissive = false;
            break;
        }
        case ENTITY_ITEMENTITY: {
            /* No 2D drop shadow: just the item icon, hovering with zz. */
            ItemEntity* ie = (ItemEntity*) e;

            /* A dying item blinks in the flat game; skip the same frames here,
             * or it vanishes in one go and the warning is lost. */
            if (item_blinking_out(ie)) break;

            s->render(s, 20, 16, item_get_sprite(&ie->item), item_get_color(&ie->item), 0);

            double yb = 0.10 + ie->zz / 24.0;

            render_billboard(wx, wz, 0.5, yb, yb + 0.5, 20, 16, 28, 24, 0);
            break;
        }
        case ENTITY_SPARK: {
            s->set_offset(s, e->x - 24, e->y - 28);
            e->render(e, s);
            s->set_offset(s, 0, 0);
            render_billboard(wx, wz, 0.5, 0.45, 0.95, 20, 20, 28, 28, 0);
            break;
        }
        case ENTITY_SMASHPARTICLE: {
            s->set_offset(s, e->x - 24, e->y - 28);
            e->render(e, s);
            s->set_offset(s, 0, 0);
            render_billboard(wx, wz, 0.75, 0.2, 0.95, 16, 18, 32, 34, 0);
            break;
        }
        case ENTITY_TEXTPARTICLE: {
            /*
             * The number is a run of 8x8 glyphs with a one-pixel black shadow,
             * drawn at (x - 4*len, y - (int)zz): zz is how far the arc has
             * carried it above the ground, in pixels, and the shadow sticks out
             * one pixel right and down of the last glyph.
             *
             * The old quad sampled a fixed 48x32 window at a fixed height (0.9
             * to 2.0 blocks) whatever zz was, so it clipped the glyphs at both
             * ends of the arc, the bottom rows as it landed and the top ones as
             * it peaked, and its bottom edge sat more than a block above the
             * floor, which is why the numbers never came down.
             *
             * Here the window is the glyph run itself at its current height, and
             * the quad is pinned to the ground plus that height. The scratch row
             * is offset so the whole arc fits: zz runs 0..28, so the run occupies
             * rows 7..43 of the 48-row scratch.
             */
            TextParticle* tp = (TextParticle*) e;
            int zz = (int) tp->zz;
            int len = tp->msgLen > 0 ? tp->msgLen : 1;
            int left = VIEW3D_SCRATCH / 2 - len * 4;
            int top = VIEW3D_TEXT_ROW - zz;

            s->set_offset(s, e->x - VIEW3D_SCRATCH / 2, e->y - VIEW3D_TEXT_ROW);
            e->render(e, s);
            s->set_offset(s, 0, 0);

            render_billboard(wx, wz,
                             (len * 8 + 1) * VIEW3D_TEXT_SCALE,
                             zz * VIEW3D_TEXT_SCALE,
                             (zz + VIEW3D_TEXT_H) * VIEW3D_TEXT_SCALE,
                             left, top, left + len * 8 + 1, top + VIEW3D_TEXT_H, 0);
            break;
        }
        default:
            break;
    }
}


/* Front-to-back sort: nearer sprites reject hidden texels behind them. */
PRIVATE int compare_refs(const void* a, const void* b) {
    float da = ((const struct ViewSprRef*) a)->depth;
    float db = ((const struct ViewSprRef*) b)->depth;

    if (da < db) return -1;
    if (da > db) return 1;
    return 0;
}


PRIVATE void push_ref(float depth, View3dRefKind kind, int a, int b, Entity* ent) {
    if (v3.numRefs >= VIEW3D_MAX_REFS) return;

    struct ViewSprRef* r = &v3.refs[v3.numRefs++];

    r->depth = depth;
    r->kind = kind;
    r->a = a;
    r->b = b;
    r->ent = ent;
}


PRIVATE void render_sprites(Level* level) {
    v3.numRefs = 0;

    for (int i = 0; i < level->entities.size; ++i) {
        Entity* e = level->entities.elements[i];

        if (e->removed || instanceof(e, ENTITY_PLAYER)) continue;

        double dx = e->x / 16.0 - v3.cam.x;
        double dz = e->y / 16.0 - v3.cam.z;
        double d = dx * v3.cam.sin - dz * v3.cam.cos;

        if (d < 0.05 || d > VIEW3D_SPR_RADIUS) continue;

        double side = dx * v3.cam.cos + dz * v3.cam.sin;

        /* Frustum check with margin for sprite width. */
        if (fabs(side) > d * 1.1 + 1.2) continue;

        push_ref((float) d, VIEW3D_REF_ENTITY, i, 0, e);
    }

    int cx = (int) floor(v3.cam.x);
    int cz = (int) floor(v3.cam.z);
    double maxD2 = (double) (VIEW3D_SPR_RADIUS * VIEW3D_SPR_RADIUS);

    for (int z = cz - VIEW3D_SPR_RADIUS; z <= cz + VIEW3D_SPR_RADIUS; ++z) {
        for (int x = cx - VIEW3D_SPR_RADIUS; x <= cx + VIEW3D_SPR_RADIUS; ++x) {
            TileId id = tile_at(level, x, z);

            if (!has_vegetation_id(id)) continue;

            double dx = x + 0.5 - v3.cam.x;
            double dz = z + 0.5 - v3.cam.z;

            if (dx * dx + dz * dz > maxD2) continue;

            double d = dx * v3.cam.sin - dz * v3.cam.cos;

            if (d < -0.9 || d > VIEW3D_SPR_RADIUS) continue;

            double side = dx * v3.cam.cos + dz * v3.cam.sin;

            if (fabs(side) > (d + 1.0) * 1.1 + 1.0) continue;

            push_ref((float) (d > 0.01 ? d : 0.01), VIEW3D_REF_TILE, x, z, null);
        }
    }

    qsort(v3.refs, (size_t) v3.numRefs, sizeof(struct ViewSprRef), compare_refs);

    for (int i = 0; i < v3.numRefs; ++i) {
        const struct ViewSprRef* r = &v3.refs[i];

        if (r->kind == VIEW3D_REF_ENTITY) {
            draw_entity_sprite(r->ent);
        } else {
            draw_vegetation(level, r->a, r->b, tile_at(level, r->a, r->b));
        }
    }
}


/* --- post-processing: lighting, fog, vignette, hurt, water ------------- */


PRIVATE void post_process(Level* level, Player* player, boolean dimmed) {
    boolean cave = level->depth < 0;
    int hurt = player->mob.hurtTime;
    double hurtAmt = hurt > 0 ? (double) hurt / 10.0 : 0.0;
    boolean swimming = player->mob.entity.is_swimming(&player->mob.entity);

    /* Fog target: horizon sky above ground, pitch black underground. */
    uint32_t horizonCol = 0;

    if (!cave) {
        horizonCol = tint_ambient(tex3d_sky_color(level->depth, v3.cam.yaw, 0.0, v3.cam.x, v3.cam.z, tile_tickCount));
    }

    int fogR = (int) ((horizonCol >> 16) & 255u);
    int fogG = (int) ((horizonCol >> 8) & 255u);
    int fogB = (int) (horizonCol & 255u);

    /* Linked world views along real X/Z: sky-island void looks down toward
     * the actual surface; surface sky looks up toward the actual sky island.
     * Both sit behind all z-buffered geometry and fade into atmospheric haze
     * toward the horizon so there is no hard cutoff line. */
    const Level* surfBelow = level->depth > 0 ? world_get_level(3) : null;
    const Level* skyAbove = level->depth == 0 ? world_get_level(4) : null;

    for (int y = 0; y < VIEW3D_H; ++y) {
        double ny = (y + 0.5 - v3.cam.yCenter) / (VIEW3D_H * 0.5);

        for (int x = 0; x < VIEW3D_W; ++x) {
            int idx = x + y * VIEW3D_W;
            float zl = v3.fb.depth[idx];
            double nx = (x + 0.5 - v3.cam.xCenter) / (VIEW3D_W * 0.5);
            uint32_t c;

            if (zl < 0.0f) {
                double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
                double ang = v3.cam.yaw + atan(xd);
                double elev;

                if (y + 0.5 < v3.cam.yCenter) {
                    elev = (v3.cam.yCenter - (y + 0.5)) / v3.cam.yCenter;
                } else {
                    elev = 0.0;
                }

                c = tex3d_sky_color(level->depth, ang, elev, v3.cam.x, v3.cam.z, tile_tickCount);

                /*
                 * Stars show on the sky of the surface, not through the sky island above
                 * it. The low clouds do not hide them: they dim them by as much as they
                 * cover the sky there (tex3d_sky_cloud), so that the stars do not stop at
                 * the edge of a cloud, as the high clouds of the island do not either.
                 */
                boolean clearSky = level->depth == 0 && view3d_starVisibility > 0;
                double cloud = clearSky ? tex3d_sky_cloud(ang, elev, v3.cam.x, v3.cam.z, tile_tickCount) : 0.0;

                if (surfBelow && y + 0.5 > v3.cam.yCenter) {
                    double yd = (y + 0.5 - v3.cam.yCenter) / v3.cam.fov;

                    if (yd > 1e-4) {
                        double d = (v3.cam.y + WORLD3D_LINK_ALTITUDE) / yd;
                        double wx = v3.cam.x + d * (v3.cam.sin + xd * v3.cam.cos);
                        double wz = v3.cam.z + d * (xd * v3.cam.sin - v3.cam.cos);
                        uint32_t g = world3d_surface_aerial_color(surfBelow, wx, wz, tile_tickCount);
                        uint32_t haze = scale_color(c, 80, 100);
                        double hf = 0.24 + 0.76 * clamp_double((d - 16.0) / 56.0, 0.0, 1.0);
                        int r0 = (int) (((g >> 16) & 255u) * 84 / 100);
                        int g0 = (int) (((g >> 8) & 255u) * 88 / 100);
                        int b0 = (int) ((g & 255u) * 100 / 100);
                        int hr = (int) ((haze >> 16) & 255u);
                        int hg = (int) ((haze >> 8) & 255u);
                        int hb = (int) (haze & 255u);

                        r0 += (int) ((hr - r0) * hf);
                        g0 += (int) ((hg - g0) * hf);
                        b0 += (int) ((hb - b0) * hf);
                        c = VIEW3D_RGB(r0, g0, b0);
                    } else {
                        c = scale_color(c, 80, 100);
                    }
                } else if (skyAbove && y + 0.5 < v3.cam.yCenter) {
                    double up = (v3.cam.yCenter - (y + 0.5)) / v3.cam.fov;
                    double upMax = v3.cam.yCenter / v3.cam.fov;

                    if (up > 1e-4) {
                        /*
                         * Where this pixel's ray meets the underside of the sky
                         * level: a horizontal plane `skyH` above the eye, the
                         * mirror image of the ground branch above, so the
                         * perspective is the camera's own and the clouds stay
                         * fixed in the world as the player walks under them.
                         *
                         * This used to be r = 10 * (upMax / up - 1), which is not
                         * a projection: it pinned the top row to the one tile
                         * straight over the camera (r = 0), so the whole top of
                         * the screen was a single tile smeared across its width,
                         * and every step handed that smear to the next tile, so
                         * the clouds stretched and jumped as the player advanced.
                         */
                        double skyH = WORLD3D_LINK_ALTITUDE - v3.cam.y;
                        double r = skyH / up;
                        double dirX = v3.cam.sin + xd * v3.cam.cos;
                        double dirZ = xd * v3.cam.sin - v3.cam.cos;
                        double wx = v3.cam.x + r * dirX;
                        double wz = v3.cam.z + r * dirZ;
                        boolean hit = false;
                        uint32_t isl = world3d_sky_underside_color(skyAbove, wx, wz, &hit);

                        /* Near the horizon dr/dy spans many tiles per pixel
                         * row (grazing foreshortening). Box-filter vertically
                         * across the pixel's span so distant coastlines stay
                         * smooth instead of shimmering into ragged teeth. */
                        double drdy = skyH / (v3.cam.fov * up * up);
                        int taps = drdy > 0.7 ? 3 : 1;
                        int cov = 0;
                        int ar = 0, ag = 0, ab = 0;

                        for (int s = 0; s < taps; ++s) {
                            double rs = r;
                            boolean hs = s == 0 ? hit : false;
                            uint32_t cs = isl;

                            if (taps == 3 && s != 0) {
                                double upS = up + (s == 1 ? 0.35 : -0.35) / v3.cam.fov;

                                if (upS <= upMax && upS > 1e-4) {
                                    rs = skyH / upS;
                                    cs = world3d_sky_underside_color(skyAbove,
                                                                   v3.cam.x + rs * dirX,
                                                                   v3.cam.z + rs * dirZ,
                                                                   &hs);
                                } else {
                                    hs = false;
                                }
                            }

                            if (hs) {
                                ++cov;
                                ar += (int) ((cs >> 16) & 255u);
                                ag += (int) ((cs >> 8) & 255u);
                                ab += (int) (cs & 255u);
                            }
                        }

                        if (cov > 0) {
                            clearSky = false;

                            /* Haze into clear blue sky (not the decorative 2D
                             * clouds behind it) so the solid island silhouette
                             * reads distinctly from background cloud puffs. */
                            uint32_t clearSky = tex3d_clear_sky_color(0, elev);
                            double alpha = (double) cov / taps;
                            double hf = 1.0 - alpha * (1.0 - (0.05 + 0.75 *
                                clamp_double((r - 26.0) / 45.0, 0.0, 1.0)));
                            int ir = ar / cov;
                            int ig = ag / cov;
                            int ib = ab / cov;
                            int sr = (int) ((clearSky >> 16) & 255u);
                            int sg = (int) ((clearSky >> 8) & 255u);
                            int sb = (int) (clearSky & 255u);

                            ir += (int) ((sr - ir) * hf);
                            ig += (int) ((sg - ig) * hf);
                            ib += (int) ((sb - ib) * hf);
                            c = VIEW3D_RGB(ir, ig, ib);
                        }
                    }
                } else if (y + 0.5 > v3.cam.yCenter && level->depth > 0) {
                    /* Fallback haze when no surface level exists (title/tests). */
                    c = scale_color(c, 80, 100);
                }

                /* Everything seen through the sky is lit by the hour. */
                if (!cave) c = tint_ambient(c);

                /* Stars are lit by themselves, so they go on after the tint. */
                if (clearSky) {
                    int star = tex3d_star_level(ang, elev, 0.0, tile_tickCount, true) * view3d_starVisibility / 255;

                    /* A thick cloud leaves a third of the light of a star, a thin one nearly all of it. */
                    star = (int) (star * (1.0 - 0.67 * cloud));

                    if (star > 0) {
                        c = VIEW3D_RGB(clamp_int((int) ((c >> 16) & 255u) + star, 0, 255),
                                       clamp_int((int) ((c >> 8) & 255u) + star, 0, 255),
                                       clamp_int((int) (c & 255u) + star + star / 8, 0, 255));
                    }
                }
            } else {
                double d = zl;
                double xd = (x + 0.5 - v3.cam.xCenter) / v3.cam.fov;
                double wx = v3.cam.x + d * v3.cam.sin + d * xd * v3.cam.cos;
                double wz = v3.cam.z - d * v3.cam.cos + d * xd * v3.cam.sin;
                int lr, lg, lb;

                sample_light_ref(wx, wz, &lr, &lg, &lb);

                uint32_t base = v3.fb.tex[idx];
                boolean isWater = (base & FB_FLAG_MASK) == FB_FLAG_WATER;

                /* A glowworm is its own light: the light of the world does not touch it. */
                if ((base & FB_FLAG_MASK) == FB_FLAG_EMISSIVE) lr = lg = lb = 255;

                base &= 0x00FFFFFFu;

                int r = (int) ((base >> 16) & 255u) * lr / 255;
                int g = (int) ((base >> 8) & 255u) * lg / 255;
                int b = (int) (base & 255u) * lb / 255;

                /* Gentle vignette + 1-LSB ordered dither against banding. */
                double vig = 1.0 - 0.22 * clamp_double(nx * nx + ny * ny, 0.0, 1.6);
                int dith = ((x + (y << 1)) & 3) - 1;

                r = clamp_int((int) (r * vig) + dith, 0, 255);
                g = clamp_int((int) (g * vig) + dith, 0, 255);
                b = clamp_int((int) (b * vig) + dith, 0, 255);

                if (swimming) {
                    r = r * 3 / 4;
                    g = g * 9 / 10;
                    b = clamp_int(b + 18, 0, 255);
                }

                /*
                 * Distance fog, set up the way Minecraft Alpha set it up.
                 *
                 * Alpha did not write a fog curve: it handed the job to the
                 * fixed-function pipeline. EntityRenderer.setupFog() sets, for
                 * the overworld:
                 *
                 *     glFogi(GL_FOG_MODE,  GL_LINEAR);
                 *     glFogf(GL_FOG_START, farPlaneDistance * 0.25F);
                 *     glFogf(GL_FOG_END,   farPlaneDistance);
                 *
                 * A straight line starting a quarter of the way out, which is
                 * the look people mean by the old fog. 1.7 moved the start to
                 * three quarters and the community has been putting it back
                 * since.
                 *
                 * Two details are copied exactly rather than approximated:
                 *
                 *   GL_LINEAR measures the distance along the eye ray, not the
                 *   depth down the middle of the screen, so two pixels at the
                 *   same depth are not equally foggy when one sits off to the
                 *   side. The ray is depth * sqrt(1 + (W/2fov)^2 nx^2 +
                 *   (H/2fov)^2 ny^2), and with W/2fov = 0.818 and H/2fov = 0.5
                 *   that reaches 1.39 at the corner of the screen, a lot of
                 *   extra haze where GL would have put it. A square root per
                 *   pixel is not worth it, so the root is expanded once:
                 *   sqrt(1+u) = 1 + u/2 - u^2/8 + O(u^3), exact to 0.1% up to
                 *   the middle of the screen and off by 2.2% at the corner,
                 *   which is invisible in a haze. Three multiplies are not.
                 *
                 *   The end has to land before the geometry runs out. Alpha let
                 *   fog go opaque at the edge of its chunks and wore the corners
                 *   peeking; here the draw distance is a hard cut at
                 *   VIEW3D_VIEW_DIST and nothing may show through it, so the
                 *   ramp closes at 87% of the draw distance and the last few
                 *   blocks are pure air colour.
                 *
                 * Underground the fog is the dark closing in and not air, so the
                 * cave keeps its own ramp.
                 */
                double nxF = nx * nx;
                double nyF = ny * ny;
                double edge = nxF * 1.4 + nyF * 0.5;
                double fog;

                if (cave) {
                    /*
                     * Underground this is the dark closing in, not air. It has
                     * to be deep enough to sell the torch without slamming to
                     * pure black while lit floor is still in view: a lava lake
                     * lights its own ground to a strong red, and a falloff that
                     * peaked at 22 blocks turned that into a red field ending on
                     * a dead straight black line across the room.
                     *
                     * So the ramp is longer and stops a little short of full
                     * black. A little light always survives, which is what a
                     * cave with a lava lake in it looks like: the far wall is
                     * dim, not painted out.
                     */
                    fog = (d - 6.0) / 20.0 + edge * 0.05;
                } else {
                    /*
                     * Surface: Alpha's density at this world's distance.
                     *
                     * Two things have to be true at once and they pull apart:
                     *
                     *   Nothing may be visible where the geometry stops. Walls
                     *   and floors are culled at 30 blocks and sprites at 16, so
                     *   the air must be opaque by 14 (VIEW3D_FOG_CLOSE) or a tree
                     *   pops in 45% fogged against a bare sky.
                     *
                     *   The air may not turn into a wall of colour in the middle
                     *   of the field of play. A straight ramp from 5.6 to 14 does
                     *   exactly that: it is 50% on at 9.8, a few steps away, and
                     *   the eye reads the whole band as pasted on.
                     *
                     * So the ramp is shaped rather than linear. Alpha's curve was
                     * linear, but its band was 16 to 64 blocks long, and
                     * squeezing a straight line into 5.6..14 is what makes the
                     * shortcut show. The curve below stays near zero well past the
                     * start, climbs through the middle and reaches full only at
                     * the end:
                     *
                     *     t = (d/close)^2, remapped so t(0.42)=0 and t(1)=1
                     *
                     * That gives 4% at 6 blocks, 19% at 8, 48% at 10 and 100% at
                     * 12, so the near field stays clear, the far field is sealed,
                     * and the change happens over the middle distance instead of
                     * in a band at the player's feet.
                     */
                    const double fogStart = VIEW3D_FOG_CLOSE * 0.42;
                    double u = nxF * 0.669 + nyF * 0.25;
                    double ray = d * (1.0 + u * (0.5 - 0.125 * u));
                    double t = (ray - fogStart) /
                               (VIEW3D_FOG_CLOSE - fogStart);

                    if (t < 0.0) t = 0.0;
                    if (t > 1.0) t = 1.0;

                    /* Squared: keeps the near field clean, seals the edge. */
                    fog = t * t;
                }
                fog = clamp_double(fog, 0.0, cave ? 0.88 : 1.0);

                /*
                 * Fog colour depends on what is being looked at.
                 *
                 * Ground and walls dissolve into the horizon sky, which is what
                 * makes distant land fade away. Water must not: the sea is
                 * nearly black-blue, so mixing it into a pale sky-blue turned
                 * everything past ~15 blocks into a flat grey slab with a hard
                 * edge against the water in front of it. Distant water fogs
                 * toward a desaturated marine blue instead, a little lighter and
                 * greyer than the near water, which is what a real sea does as
                 * the air thickens. The far plane then reaches the horizon
                 * without a step.
                 */
                if (isWater && !cave) {
                    /*
                     * Marine haze: the near water lifted toward a muted blue-grey,
                     * never toward the sky.
                     *
                     * Surface only. Underground there is no daylight to scatter
                     * and the cave fog is near black, so lifting water toward a
                     * light grey-blue made every underground lake glow like a
                     * lamp. The cave's darkness should swallow it like everything
                     * else down there.
                     */
                    const int wr = 82 * view3d_ambientR / 255;
                    const int wg = 104 * view3d_ambientG / 255;
                    const int wb = 140 * view3d_ambientB / 255;

                    /*
                     * Two-stage fade, and the second stage is the one that
                     * matters.
                     *
                     * Stage one is the marine tint: the sea lifts toward a muted
                     * blue-grey rather than the pale sky, because mixing deep
                     * water with a light blue turns the middle distance into a
                     * flat slab with a hard edge against the water in front of
                     * it.
                     *
                     * Stage two is the horizon. This used to be a single ramp
                     * scaled by 0.85, so water could never reach the sky colour
                     * and still held 15% of its own blue at full fog. Over open
                     * sea that drew a hard dark bar across the horizon that no
                     * amount of fog could erase, because the fog was never
                     * allowed to finish. It is the same failure the trees had:
                     * something that stops short of the horizon and stays
                     * visible.
                     *
                     * So water takes the full fog like any other surface. The
                     * marine tint covers only the first part of the ramp, a
                     * wetter, greener sea up close, and past half fog the water
                     * fades through that tint into the horizon colour the ground
                     * uses. Land and sea therefore meet the sky at exactly the
                     * same colour, which is what removes the bar.
                     */
                    double marine = fog < 0.5 ? fog * 2.0 : 1.0;
                    double wf = fog * marine;

                    r += (int) ((wr - r) * wf);
                    g += (int) ((wg - g) * wf);
                    b += (int) ((wb - b) * wf);

                    /* Second stage: from marine tint to horizon, by fog. */
                    r += (int) ((fogR - r) * fog);
                    g += (int) ((fogG - g) * fog);
                    b += (int) ((fogB - b) * fog);
                    c = VIEW3D_RGB(r, g, b);
                } else if (fog >= 1.0) {
                    c = VIEW3D_RGB(fogR, fogG, fogB);
                } else {
                    r += (int) ((fogR - r) * fog);
                    g += (int) ((fogG - g) * fog);
                    b += (int) ((fogB - b) * fog);
                    c = VIEW3D_RGB(r, g, b);
                }
            }

            /* Hurt vignette / red flash, deterministic like POTC's Random(111). */
            if (hurtAmt > 0.0) {
                double rad = sqrt(nx * nx + ny * ny);
                double a = hurtAmt * clamp_double(0.18 + (rad - 0.35) * 0.85, 0.0, 0.85);
                unsigned int grain = tex3d_hash2(x, y, 111u);

                a = clamp_double(a + ((int) (grain & 7u) - 3) * 0.015, 0.0, 0.9);

                int r = (int) ((c >> 16) & 255u);
                int g = (int) ((c >> 8) & 255u);
                int b = (int) (c & 255u);

                r += (int) ((225 - r) * a);
                g += (int) ((16 - g) * a);
                b += (int) ((16 - b) * a);
                c = VIEW3D_RGB(clamp_int(r, 0, 255), clamp_int(g, 0, 255), clamp_int(b, 0, 255));
            }

            if (dimmed) {
                c = (c & 0x00FCFCFCu) >> 2;
            }

            v3.fb.rgb[idx] = c;
        }
    }
}


/* --- held item, swing and crosshair (POTC Screen.render) ---------------- */


PRIVATE void draw_held_item(Player* player) {
    Item* shown = player->attackTime > 0 && player->attackItem
                ? player->attackItem : player->activeItem;
    const uint32_t* icon = null;
    uint32_t itemIcon[64];
    int lightFloor = 150;

    if (shown) {
        clear_scratch();
        item_render_icon(shown, v3.scratch, 0, 0);

        boolean any = false;

        for (int ty = 0; ty < 8; ++ty) {
            for (int tx = 0; tx < 8; ++tx) {
                byte p = v3.scratch->pixels[tx + ty * VIEW3D_SCRATCH];

                itemIcon[tx + ty * 8] = p == 255 ? 0xFFFFFFFFu : tex3d_pal_rgb[p];
                if (p != 255) any = true;
            }
        }

        if (any) icon = itemIcon;
    }

    if (!icon) icon = v3.fistTex;

    /* In caves the hand is lit by the local light, never below ~55%. */
    if (v3.frameLevel->depth < 0) {
        int lr, lg, lb;

        sample_light_ref(v3.cam.x, v3.cam.z, &lr, &lg, &lb);
        int m = (lr + lg + lb) / 3;

        lightFloor = clamp_int(m, 115, 255);
    } else {
        /* Above ground the hand is in the hour's light, never below the same ~45% the caves use. */
        lightFloor = clamp_int(245 * (view3d_ambientR + view3d_ambientG + view3d_ambientB) / 765, 115, 245);
    }

    int atkMax = player->attackItem ? 10 : 5;
    double prog = player->attackTime > 0
                ? clamp_double((double) (atkMax - player->attackTime) / atkMax, 0.0, 1.0) : 0.0;
    double swing = fastmath_sin(prog * M_PI);
    boolean swinging = player->attackTime > 0;

    double bobX = swinging ? 0.0 : v3.turnBob * 12.0;
    double bobY = swinging ? 0.0 : fastmath_sin(v3.bobPhase) * v3.bob * 2.4 + v3.bob * 1.5;

    const int scale = 5;   /* 8x8 -> 40x40, POTC's chunky foreground scale */
    int size = 8 * scale;
    int baseX = VIEW3D_W - size - 10 + (int) bobX - (int) (swing * 88.0);
    int baseY = VIEW3D_H - size + 2 + (int) bobY - (int) (swing * 26.0);

    /* Pivot near the grip (bottom-right), arcing inward on a swing. */
    double pivX = baseX + size * 0.85;
    double pivY = baseY + size * 0.85;
    double ang = -swing * 0.65;
    double ca = fastmath_cos(ang);
    double sa = fastmath_sin(ang);

    /* Drop shadow first via darkened copy offset by 2px is implicit in the
     * dark palette outline; draw rotated nearest-neighbour texels. */
    int pad = (int) (size * 0.5) + 4;
    int x0 = clamp_int(baseX - pad, 0, VIEW3D_W);
    int y0 = clamp_int(baseY - pad, 0, VIEW3D_H);
    int x1 = clamp_int(baseX + size + pad, 0, VIEW3D_W);
    int y1 = clamp_int(baseY + size + pad, 0, VIEW3D_H);

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            double dx = x + 0.5 - pivX;
            double dy = y + 0.5 - pivY;
            double lx = dx * ca + dy * sa + pivX - baseX;
            double ly = -dx * sa + dy * ca + pivY - baseY;
            int tx = (int) floor(lx / scale);
            int ty = (int) floor(ly / scale);

            if (tx < 0 || tx >= 8 || ty < 0 || ty >= 8) continue;

            uint32_t c = icon[tx + ty * 8];

            if (c == 0xFFFFFFFFu) continue;

            v3.fb.rgb[x + y * VIEW3D_W] = scale_color(c, lightFloor, 255);
        }
    }
}


PRIVATE void draw_crosshair(void) {
    int cx = VIEW3D_W / 2;
    int cy = (int) v3.cam.yCenter;
    STATIC const int dx[5] = {0, -2, 2, 0, 0};
    STATIC const int dy[5] = {0, 0, 0, -2, 2};

    for (int i = 0; i < 5; ++i) {
        int x = cx + dx[i];
        int y = cy + dy[i];

        if (x < 0 || x >= VIEW3D_W || y < 0 || y >= VIEW3D_H) continue;

        uint32_t old = v3.fb.rgb[x + y * VIEW3D_W];
        uint32_t inv = (~old) & 0x00FFFFFFu;
        uint32_t r = (((old >> 16) & 255u) + ((inv >> 16) & 255u)) >> 1;
        uint32_t g = (((old >> 8) & 255u) + ((inv >> 8) & 255u)) >> 1;
        uint32_t b = ((old & 255u) + (inv & 255u)) >> 1;

        v3.fb.rgb[x + y * VIEW3D_W] = VIEW3D_RGB(r, g, b);
    }
}


/* --- frame entry point -------------------------------------------------- */


PRIVATE void view3d_render_impl(FirstPersonView* this, Level* level, Player* player, boolean dimmed) {
    (void) this;
    if (!view3d_is_enabled() || !level || !player) return;

    v3.frameLevel = level;

    /* Per-frame terrain invalidation: mining/placing rock or cloud tiles
     * between ticks must update terraces and cloud domes immediately. */
    world3d_forget_level();

    /*
     * The camera is a Camera object now, and this is the one place that
     * fills it in for a frame. sin/cos are cached on the instance because
     * every to_view()/ray() call would otherwise recompute them; there are
     * tens of thousands per frame.
     */
    double swimSink = player->mob.entity.is_swimming(&player->mob.entity) ? 0.14 : 0.0;

    camera_set_position(&v3.cam,
                        player->mob.entity.x / 16.0,
                        VIEW3D_EYE_HEIGHT - swimSink + fastmath_sin(v3.bobPhase * 0.5) * v3.bob * 0.018,
                        player->mob.entity.y / 16.0);
    camera_set_yaw(&v3.cam, v3.cam.yaw);
    camera_set_viewport(&v3.cam, VIEW3D_W * 0.5, VIEW3D_H * 0.5 - 8.0, VIEW3D_H);

    for (int i = 0; i < VIEW3D_PIXELS; ++i) {
        v3.fb.depth[i] = VIEW3D_FAR;
        v3.fb.tex[i] = 0;
    }

    /* The hour of the day, for everything above ground. */
    if (level->depth >= 0) {
        daylight_ambient(updater_dayTicks, &view3d_ambientR, &view3d_ambientG, &view3d_ambientB);
    } else {
        view3d_ambientR = view3d_ambientG = view3d_ambientB = 255;
    }

    /* None while the ambient light is above three fifths of full, all of them below a third. */
    view3d_starVisibility = clamp_int((459 - (view3d_ambientR + view3d_ambientG + view3d_ambientB)) * 255 / 191, 0, 255);

    reset_vert_cache();
    collect_lights(level, player);
    build_light_grid(level);

    TileId camTile = tex3d_tile_id(level, (int) floor(v3.cam.x), (int) floor(v3.cam.z));

    if (is_solid_block_id(camTile)) {
        /* Teleport/knockback inside solid rock - or inside a vein, which fills
         * its column the same way: never expose sky or void through
         * back-facing faces; show close-up rock instead. */
        const uint32_t* tex = tex3d_interior_texture(level, camTile == TILE_HARD_ROCK ? TILE_HARD_ROCK : TILE_ROCK);

        for (int y = 0; y < VIEW3D_H; ++y) {
            for (int x = 0; x < VIEW3D_W; ++x) {
                int idx = x + y * VIEW3D_W;

                v3.fb.depth[idx] = 0.25f;
                v3.fb.tex[idx] = tex[(x & 15) + ((y & 15) << 4)];
            }
        }
    } else {
        render_walls(level);
        render_banks(level);
        render_cloud_volume(level);
        render_cave_ceiling(level);
        render_floors(level);
        render_sprites(level);
    }

    post_process(level, player, dimmed);

    if (!dimmed) {
        draw_held_item(player);
        draw_crosshair();
    }
}


PRIVATE uint32_t view3d_rgb_at_impl(FirstPersonView* this, int x, int y) {
    (void) this;
    if (!v3.fb.rgb || x < 0 || x >= VIEW3D_W || y < 0 || y >= VIEW3D_H) {
        return 0;
    }

    return v3.fb.rgb[x + y * VIEW3D_W];
}


/* --- The class: constructor, methods, and the wrappers the game calls --- */


/*
 * The static constructor, called once from render3d.c. This is the Java
 * `static { ... }` block that builds the singleton: it installs every method
 * pointer and puts the embedded classes into a known state. Nothing is
 * allocated here: init() does that on the first F7, so a 2D-only session
 * pays nothing for the 3D mode existing.
 */
PUBLIC void view3d_create(void) {
    camera_create(&v3.cam);
    lightgrid_create(&v3.light);

    v3.init          = view3d_init_impl;
    v3.free          = view3d_free_impl;
    v3.buffer_bytes  = view3d_buffer_bytes_impl;
    v3.enabled       = view3d_is_enabled_impl;
    v3.set_enabled   = view3d_set_enabled_impl;
    v3.reset_camera  = view3d_reset_camera_impl;
    v3.facing_dir    = view3d_facing_dir_impl;
    v3.aim_tile      = view3d_aim_tile_impl;
    v3.player_tick   = view3d_player_tick_impl;
    v3.render        = view3d_render_impl;
    v3.rgbAt         = view3d_rgb_at_impl;
    v3.set_yaw       = view3d_set_yaw_impl;
    v3.debug_yaw     = view3d_debug_yaw_impl;

    v3.initialized = false;
    v3.isEnabled = false;
}


/*
 * The game-facing wrappers.
 *
 * Every name the rest of the tree already calls lives here and does one
 * thing: hand the singleton to its method. They exist so render3d.c and
 * the game loop do not have to know that the renderer became an object, and so a
 * future second view (a map, a mirror) could use the class without going
 * through the singleton.
 */
PUBLIC void view3d_init(void)                      { firstPersonView.init(&firstPersonView); }
/*
 * Like view3d_is_enabled() this runs at shutdown in sessions that never pressed
 * F7, when view3d_create() has not installed the method yet, so it checks.
 */
PUBLIC void view3d_free(void) {
    if (firstPersonView.free) firstPersonView.free(&firstPersonView);
}
PUBLIC size_t view3d_buffer_bytes(void)            { return firstPersonView.buffer_bytes(&firstPersonView); }
/*
 * True only when the view is on. The method pointer is installed by
 * view3d_create(), which render3d_set() calls the first time the mode is
 * switched on, so in a session that never presses F7 every wrapper in this
 * file is calling through a null pointer. This one is asked by code that
 * runs in both modes, so it answers instead of crashing.
 */
PUBLIC boolean view3d_is_enabled(void) {
    return firstPersonView.enabled ? firstPersonView.enabled(&firstPersonView) : false;
}
PUBLIC void view3d_set_enabled(boolean enabled)    { firstPersonView.set_enabled(&firstPersonView, enabled); }
PUBLIC void view3d_reset_camera(Player* p, boolean snap) {
    firstPersonView.reset_camera(&firstPersonView, p, snap);
}
PUBLIC int view3d_facing_dir(void)                 { return firstPersonView.facing_dir(&firstPersonView); }
PUBLIC boolean view3d_aim_tile(Level* l, Player* p, int* x, int* y) {
    return firstPersonView.aim_tile(&firstPersonView, l, p, x, y);
}
PUBLIC void view3d_player_tick(Player* p)          { firstPersonView.player_tick(&firstPersonView, p); }
PUBLIC void view3d_render(Level* l, Player* p, boolean dimmed) {
    firstPersonView.render(&firstPersonView, l, p, dimmed);
}
PUBLIC uint32_t view3d_rgb_at(int x, int y)        { return firstPersonView.rgbAt(&firstPersonView, x, y); }
PUBLIC void view3d_set_yaw(double rad)             { firstPersonView.set_yaw(&firstPersonView, rad); }
PUBLIC void view3d_debug_yaw(double* out)          { firstPersonView.debug_yaw(&firstPersonView, out); }
