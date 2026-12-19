/*
 * ore_tile.c - Behaviour of an ore vein (Java: tile.OreTile).
 *
 * A single implementation for all three ores: the resource it drops, and
 * with it the colour of the vein, is decided when it is built. The pickaxe
 * wears it down until it turns into dirt. Veins also glow a little, which
 * is how they show in a dark cave.
 */
#include "tile.h"
#include "ore_tile.h"

#include <stdio.h>
#include <stdlib.h>

#include "../../entity/item_entity.h"
#include "../../entity/particle/smash_particle.h"
#include "../../entity/particle/text_particle.h"
#include "../../gfx/color.h"
#include "../../item/item.h"
#include "../../item/resource/resource.h"
#include "../../item/resource_item.h"


/* Constructor: stores the resource to drop and derives the vein's colour. */
PUBLIC void oretile_init(Tile* this, TileId id, Resource* toDrop) {
    tile_init(this, id);

    override_all(this, oretile, render, may_pass, hurt, bumped_into, interact, get_light_radius, get_light_intens_reduce);

    this->add.ore.toDrop = toDrop;
    this->add.ore.color = toDrop->color & 0xffff00;
}


/* Veins glow faintly, enough to find one in the dark. Java: OreTile.getLightRadius() { return 3; } (Minicraft Delux) */
PUBLIC OVERRIDE int oretile_get_light_radius(Tile* this, Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 3;
}


/* The glow is held far back, to a quarter of full. Java: OreTile.getLightIntensReduce() { return 180; } (Minicraft Delux) */
PUBLIC OVERRIDE int oretile_get_light_intens_reduce(Tile* this, Level* level, int x, int y) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    return 180;
}


/* Ore is solid. Java: OreTile.mayPass() { return false; } */
PUBLIC OVERRIDE boolean oretile_may_pass(Tile* this, Level* level, int x, int y, Entity* e) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    #ifdef GODMODE
        if (instanceof(e, ENTITY_PLAYER)) return true;
    #else
        (void) e;
    #endif

    return false;
}


/* Bumping into a vein deals 3 damage. Java: OreTile.bumpedInto() */
PUBLIC OVERRIDE void oretile_bumped_into(Tile* this, Level* level, int xt, int yt, Entity* entity) {
    (void) level;

    entity->hurt_tile(entity, this->id, xt, yt, 3);
}


/* Draws the vein, re-tinted every frame with the resource's colour. */
PUBLIC OVERRIDE void oretile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    this->add.ore.color = (this->add.ore.toDrop->color & 0xffffff00) + color_get(level->dirtColor);

    screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(15, 8), this->add.ore.color, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(16, 8), this->add.ore.color, 0);
    screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(15, 9), this->add.ore.color, 0);
    screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(16, 9), this->add.ore.color, 0);
}


/* A swing: drops part of the resource and, once exhausted, leaves dirt.
 * Java: OreTile.hurt(Level, int, int, int dmg) */
PUBLIC void oretile_hurt_dmg(Tile* this, Level* level, int x, int y, int dmg) {
    int damage = level->get_data(level, x, y) + 1;

    SmashParticle* smash = new(SmashParticle);

    smashparticle_create(smash, x * 16 + 8, y * 16 + 8);
    level->add(level, &smash->entity);

    TextParticle* txt = new(TextParticle);
    String tx_ = string_value_of(dmg);
    textparticle_create(txt, tx_, x * 16 + 8, y * 16 + 8, color_get4(-1, 500, 500, 500));
    level->add(level, &txt->entity);

    Random* random = &this->random;

    if (dmg > 0) {
        int count = random->next_int(random, 2);

        if (damage >= random->next_int(random, 10) + 3) {
            level->set_tile(level, x, y, tile_tiles[TILE_DIRT], 0);
            count += 2;
        } else {
            level->set_data(level, x, y, damage);
        }

        for (int i = 0; i < count; ++i) {
            ItemEntity* entity = new(ItemEntity);
            Item item;

            resourceitem_create(&item, this->add.ore.toDrop);

            itementity_create(entity, item,
                    x * 16 + random->next_int(random, 10) + 3,
                    y * 16 + random->next_int(random, 10) + 3);
            level->add(level, (Entity*) entity);
        }
    }
}


/* The pickaxe mines the vein, spending stamina. */
PUBLIC OVERRIDE boolean oretile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir) {
    (void) attackDir;

    if (item->id == ITEM_TOOL) {
        if (item->add.tool.type == TOOL_PICKAXE) {
            if (player_pay_stamina(player, 6 - item->add.tool.level)) {
                oretile_hurt_dmg(this, level, xt, yt, 1);
                return true;
            }
        }
    }

    return false;
}


/* Generic hits do not damage it: they only show the impact. */
PUBLIC OVERRIDE void oretile_hurt(Tile* this, Level* level, int x, int y, Mob* source, int dmg, int attackDir) {
    (void) source;
    (void) dmg;
    (void) attackDir;

    oretile_hurt_dmg(this, level, x, y, 0);
}
