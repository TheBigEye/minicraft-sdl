/*
 * entity.h - The Entity class (Java: com.mojang.ld22.entity.Entity).
 *
 * Everything that is drawn or interacted with in the world (mobs,
 * furniture, dropped items, particles) starts from an Entity. Inheritance
 * is by composition: Entity is always the FIRST member of the struct, so a
 * pointer to the subclass also works as a pointer to Entity:
 *
 *     Entity  <- Mob <- Player / Slime / Zombie / AirWizard
 *     Entity  <- Furniture
 *     Entity  <- ItemEntity / Spark / SmashParticle / TextParticle
 *
 * Each object carries its own methods, installed by its create():
 * entity_create() puts in the base class ones and every subclass overrides
 * the ones it needs, just as Java's subclasses override the methods of
 * their parent. There are no vtables.
 *
 * The methods the original Java never overrides (init, intersects, move,
 * move2, interact, remove) stay as plain functions.
 */
#ifndef ENTITY_ENTITY_H_
#define ENTITY_ENTITY_H_ 1

#include "entity_id.h"

#include "../gfx/screen.h"
#include "../utils/javalang.h"
#include "../level/tile/tile_id.h"
#include "../utils/java_random.h"
#include "../utils/utils.h"

/* Forward declarations: Entity is referenced from all over the tree. */
struct Mob;
struct Player;
struct Item;
struct ItemEntity;
struct Level;

typedef struct Entity Entity;

/*
 * Java's `e instanceof Player`, for the leaf classes: it compares the class
 * tag, so it is true only for that exact class, not for its subclasses.
 * Use it wherever Java would test against a concrete class.
 *
 *     if (instanceof(e, ENTITY_PLAYER)) { ... }
 */
#define instanceof(entity, id)  ((entity)->type == (id))

/*
 * The methods of Java's Entity, declared once: these are the base class
 * implementations, and the slots of the struct below take their types from
 * them (see method() in javalang.h). They are declared here because the
 * subclasses need them by name, both to inherit them and to call them from
 * their own overrides.
 */
PUBLIC void    entity_tick(Entity* this);
PUBLIC void    entity_render(Entity* this, Screen* screen);
PUBLIC boolean entity_blocks(Entity* this, Entity* other);
PUBLIC void    entity_hurt(Entity* this, struct Mob* source, int dmg, int attackDir);
PUBLIC void    entity_hurt_tile(Entity* this, TileId tile, int x, int y, int dmg);
PUBLIC void    entity_touched_by(Entity* this, Entity* other);
PUBLIC boolean entity_is_blockable_by(Entity* this, struct Mob* mob);
PUBLIC void    entity_touch_item(Entity* this, struct ItemEntity* item);
PUBLIC boolean entity_can_swim(Entity* this);
PUBLIC boolean entity_use(Entity* this, struct Player* player, int attackDir);
PUBLIC int     entity_get_light_radius(Entity* this);
PUBLIC int     entity_get_light_intens_reduce(Entity* this);
PUBLIC int     entity_get_light_y_shift(Entity* this);
PUBLIC void    entity_die(Entity* this);
PUBLIC void    entity_do_hurt(Entity* this, int damage, int attackDir);
PUBLIC boolean entity_is_swimming(Entity* this);
PUBLIC void    entity_free(Entity* this);

struct Entity {
    /* --- methods: installed by entity_create(), overridden by subclasses --- */

    /* Java: Entity.tick() */
    method(entity_tick) tick;
    /* Java: Entity.render(Screen) */
    method(entity_render) render;
    /* Java: Entity.blocks(Entity) */
    method(entity_blocks) blocks;
    /*
     * Java: Entity.hurt(Mob mob, int dmg, int attackDir).
     *
     * Java overloads hurt() on its arguments, hurt(Mob, int, int) and
     * hurt(Tile, int, int, int), so the port keeps one slot per
     * signature: this one and hurt_tile below. See javalang.h: the macros
     * there give a single name at the call site when that is wanted.
     */
    method(entity_hurt) hurt;
    /* Java: Entity.hurt(Tile, int, int, int), the second hurt() overload. */
    method(entity_hurt_tile) hurt_tile;
    /* Java: Entity.touchedBy(Entity) */
    method(entity_touched_by) touched_by;
    /* Java: Entity.isBlockableBy(Mob) */
    method(entity_is_blockable_by) is_blockable_by;
    /* Java: Entity.touchItem(ItemEntity) */
    method(entity_touch_item) touch_item;
    /* Java: Entity.canSwim() */
    method(entity_can_swim) can_swim;
    /* Java: Entity.use(Player, int) */
    method(entity_use) use;
    /* Java: Entity.getLightRadius() */
    method(entity_get_light_radius) get_light_radius;
    /* How much weaker than full the light is at its centre, 0..255.
     * Java: Entity.getLightIntensReduce() (Minicraft Delux) */
    method(entity_get_light_intens_reduce) get_light_intens_reduce;
    /* Pixels the light's centre sits below the entity's position.
     * Java: Entity.getLightYShift() (Minicraft Delux) */
    method(entity_get_light_y_shift) get_light_y_shift;
    /* Java: Mob.die() */
    method(entity_die) die;
    /* Java: Mob.doHurt(int, int) */
    method(entity_do_hurt) do_hurt;
    /* Java: Mob.isSwimming() */
    method(entity_is_swimming) is_swimming;
    /* Frees what the object owns, not the struct itself. C-only. */
    method(entity_free) free;

    /* --- data --- */

    /* Class tag: this is where Java used instanceof. */
    EntityId type;
    /* Java: `protected Random random`, shared with every subclass. */
    Random random;
    /* Position, in pixels. */
    int x, y;
    /* Half the bounding box, in pixels. Java: `protected int xr, yr`. */
    int xr, yr;
    struct Level* level;
    /*
     * The tile whose bucket this entity is registered in, in tiles, not
     * pixels. Java keeps exactly the same pair (xTileO, zTileO) inside the
     * entity, for exactly the same reason: the level's tile buckets are
     * keyed by position, and the position is already stale by the time an
     * entity is being removed, so the entity is the only thing that can
     * reliably say which bucket it is in.
     *
     * Guessing from x/y instead, which is what level_remove() and the
     * compaction in level_tick() used to do, leaves the entity in a stale bucket
     * whenever it was moved before being removed. The stale pointer is then a
     * dangling read a moment later, once the entity is freed.
     */
    int tileX, tileY;
    /* Java: `public boolean removed` */
    boolean removed;
};

/* Constructor: installs the base class methods. Java: Entity() */
PUBLIC void entity_create(Entity* this);

/*
 * The methods the original Java never overrides, so they stay as plain
 * functions instead of taking a slot in every subclass.
 */
PUBLIC void    entity_remove(Entity* this);
PUBLIC void    entity_init(Entity* this, struct Level* level);
PUBLIC boolean entity_intersects(Entity* this, int x0, int y0, int x1, int y1);
PUBLIC boolean entity_move(Entity* this, int xa, int ya);
PUBLIC boolean entity_move2(Entity* this, int xa, int ya);
PUBLIC boolean entity_interact(Entity* this, struct Player* player, struct Item* item, int attackDir);

#endif /* ENTITY_ENTITY_H_ */
