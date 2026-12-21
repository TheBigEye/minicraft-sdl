/*
 * glowworm.c - The Glowworm mob (Java: com.mojang.ld22.entity.mob.Glowworm of
 * Minicraft Delux).
 *
 * A single glowing dot that drifts between trees, only in the dark. It moves in
 * short hops of random direction and rests for a long while between them,
 * perched on a tree; its light flickers.
 */
#include "glowworm.h"

#include <stdlib.h>

#include "../game.h"
#include "../updater.h"
#include "../gfx/color.h"
#include "../gfx/daylight.h"
#include "../gfx/screen.h"
#include "../level/level.h"
#include "../level/tile/tile.h"
#include "mob.h"


/*
 * The flicker's own source of numbers, for the same reason as the lantern's: the
 * radius is asked for once per frame to draw it, so more frames must not take
 * more numbers out of the entity's own stream (C-only).
 */
STATIC Random glowworm_flicker;
STATIC boolean glowworm_flickerReady = false;


/* Constructor: it starts out unplaced; find_start_pos() puts it on a tree. */
PUBLIC void glowworm_create(Glowworm* this) {
    mob_create(&this->mob);   /* super(): Mob already installs its methods */

    /* What the Glowworm class overrides from Mob.
     * Java: class Glowworm extends Mob */
    override_all(this->mob, glowworm, find_start_pos);
    override_all(this->mob.entity, glowworm, tick, render, blocks, do_hurt, get_light_radius, get_light_intens_reduce);

    this->mob.entity.type = ENTITY_GLOWWORM;

    this->xa = this->ya = 0;
    this->randomWalkTime = 0;
    this->waitTime = 0;
}


/*
 * Fades out with the dawn, then wanders: it hops now and then (one pixel on one
 * tick in four) and while it is perched on a tree it rests a long time between
 * hops.
 */
PUBLIC OVERRIDE void glowworm_tick(Glowworm* this) {
    Entity* entity = &this->mob.entity;
    Random* random = &entity->random;

    Tile* tile = entity->level->get_tile(entity->level, entity->x >> 4, entity->y >> 4);

    if (updater_dayTime == GLOWWORM_FADE_EARLY) {
        if (random->next_int(random, GLOWWORM_FADE_EARLY_ODDS) == 0 && tile->id == TILE_TREE) {
            entity_remove(entity);
            return;
        }
    } else if (updater_dayTime == GLOWWORM_FADE_LATE) {
        if (random->next_int(random, GLOWWORM_FADE_LATE_ODDS) == 0 && tile->id == TILE_TREE) {
            entity_remove(entity);
            return;
        }
    } else if (updater_dayTime == 0) {
        entity_remove(entity);
        return;
    }

    mob_tick(&this->mob);   /* Java: super.tick() */

    int speed = (this->mob.tickTime & 3) == 3 ? 1 : 0;

    if (!this->mob.move(&this->mob, this->xa * speed, this->ya * speed)
            || this->randomWalkTime == 0 || random->next_int(random, 20) == 0) {

        if (this->randomWalkTime != 0) {
            this->waitTime = 20 + random->next_int(random, 60);
        }

        if (this->waitTime == 0 || tile->id != TILE_TREE) {
            this->randomWalkTime = 20;
            this->xa = (random->next_int(random, 3) - 1) * random->next_int(random, 2);
            this->ya = (random->next_int(random, 3) - 1) * random->next_int(random, 2);
        } else {
            this->xa = this->ya = 0;
        }
    }

    if (this->randomWalkTime > 0) {
        --this->randomWalkTime;

        if (this->randomWalkTime == 0 && (this->xa != 0 || this->ya != 0)) {
            this->waitTime = 180 + random->next_int(random, 60);
        }
    } else if (this->waitTime > 0) {
        --this->waitTime;
    }
}


/* One 8x8 sprite, centred on the glowworm's x and hanging from its y. */
PUBLIC OVERRIDE void glowworm_render(Glowworm* this, Screen* screen) {
    int col = color_get4(-1, -1, 222, 550);

    screen->render(screen, this->mob.entity.x - 4, this->mob.entity.y, SPRITE(10, 3), col, 0);
}


/* Mostly 1, sometimes it goes out (0), once in a while it flares up (2). */
PUBLIC OVERRIDE int glowworm_get_light_radius(Glowworm* this) {
    (void) this;

    if (!glowworm_flickerReady) {
        random_create(&glowworm_flicker);
        glowworm_flickerReady = true;
    }

    if (glowworm_flicker.next_int(&glowworm_flicker, 10) == 0) return 0;
    if (glowworm_flicker.next_int(&glowworm_flicker, 100) == 0) return 2;

    return 1;
}


/* A soft light: a fifth of the way from full to nothing. */
PUBLIC OVERRIDE int glowworm_get_light_intens_reduce(Glowworm* this) {
    (void) this;

    return 51;
}


/*
 * Picks a random square and takes it if it is a tree with room around it: no
 * more than two other glowworms within four squares.
 */
PUBLIC OVERRIDE boolean glowworm_find_start_pos(Glowworm* this, Level* level) {
    Random* random = &this->mob.entity.random;

    int x = random->next_int(random, level->w);
    int y = random->next_int(random, level->h);

    int xx = x * 16 + 8;
    int yy = y * 16 + 8;

    Tile* tile = level->get_tile(level, x, y);

    if (tile->id != TILE_TREE) return false;

    int r = 4 * 16;

    ArrayList ents;

    arraylist_create(&ents);

    level->get_entities(level, &ents, xx - r, yy - r, xx + r, yy + r);

    int count = 0;

    for (int i = 0; i < ents.size; ++i) {
        Entity* e = ents.elements[i];

        if (instanceof(e, ENTITY_GLOWWORM)) ++count;
    }

    ents.free(&ents);

    if (count > 2) return false;

    this->mob.entity.x = xx;
    this->mob.entity.y = yy;

    return true;
}


/* It floats through everything: nothing stops for a glowworm. */
PUBLIC OVERRIDE boolean glowworm_blocks(Glowworm* this, Entity* other) {
    (void) this;
    (void) other;

    return false;
}


/* Nothing hurts it. */
PUBLIC OVERRIDE void glowworm_do_hurt(Glowworm* this, int damage, int attackDir) {
    (void) this;
    (void) damage;
    (void) attackDir;
}


/*
 * Java (GameState.tick):
 *
 *     if (oldDayTime != dayTime) {
 *         if (dayTime == 4) for 100 times: spawn a glowworm on the surface
 *     } else if (dayTime >= 4 && dayTime <= 6) spawn one glowworm on the surface
 *
 * A failed spawn is dropped. Java leaves the object for the garbage collector;
 * here it is freed.
 */
PUBLIC void glowworm_spawn_tick(Level* level, int oldPhase, int phase) {
    int tries = 0;

    if (oldPhase != phase) {
        if (phase == GLOWWORM_SPAWN_FIRST) tries = GLOWWORM_SWARM;
    } else if (phase >= GLOWWORM_SPAWN_FIRST && phase <= GLOWWORM_SPAWN_LAST) {
        tries = 1;
    }

    for (int i = 0; i < tries; ++i) {
        Glowworm* worm = new(Glowworm);

        glowworm_create(worm);

        if (worm->mob.find_start_pos(&worm->mob, level)) {
            level->add(level, &worm->mob.entity);
        } else {
            worm->mob.entity.free(&worm->mob.entity);
            delete(worm);
        }
    }
}
