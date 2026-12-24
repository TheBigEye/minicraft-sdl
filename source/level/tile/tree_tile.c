/*
 * tree_tile.c - Behaviour of the tree (Java: tile.TreeTile).
 *
 * Damage accumulates in the data byte: at 20 points the tree falls,
 * leaving grass, and drops wood and acorns. Every hit may also shake an
 * apple loose.
 */
#include "tile.h"
#include "tree_tile.h"

#include <stdio.h>
#include <stdlib.h>

#include "../../entity/item_entity.h"
#include "../../entity/particle/smash_particle.h"
#include "../../entity/particle/text_particle.h"
#include "../../gfx/color.h"
#include "../../item/resource_item.h"


/* Constructor: a solid tree, blending with grass and felled with an axe. */
PUBLIC void treetile_init(Tile* this, TileId id) {
    tile_init(this, id);

    override_all(this, treetile, render, may_pass, hurt, interact, tick);

    this->connects_to_grass = true;
}


/*
 * The tree is solid, except for a glowworm, which drifts through it.
 * Java: TreeTile.mayPass() { return false; } (Delux: `e instanceof Glowworm` first)
 */
PUBLIC OVERRIDE boolean treetile_may_pass(Tile* this, Level* level, int x, int y, Entity* e) {
    (void) this;
    (void) level;
    (void) x;
    (void) y;

    if (instanceof(e, ENTITY_GLOWWORM)) return true;

    #ifdef GODMODE
        if (instanceof(e, ENTITY_PLAYER)) return true;
    #else
        (void) e;
    #endif

    return false;
}


/*
 * Accumulated damage: it may shake an apple loose, shows the hit and, at
 * 20, fells the tree, dropping wood and acorns.
 * Java: TreeTile.hurt(Level, int, int, int dmg)
 */
PUBLIC void treetile_hurt_dmg(Tile* this, Level* level, int x, int y, int dmg) {
    Random* random = &this->random;

    int count = random->next_int(random, 10) == 0 ? 1 : 0;

    for (int i = 0; i < count; i++) {
        Item res;
        ItemEntity* ent = new(ItemEntity);

        resourceitem_create(&res, &resource_apple);

        int xx = x * 16 + random->next_int(random, 10) + 3;
        int yy = y * 16 + random->next_int(random, 10) + 3;

        itementity_create(ent, res, xx, yy);
        level->add(level, &ent->entity);
    }

    int damage = level->get_data(level, x, y) + dmg;

    SmashParticle* smash = new(SmashParticle);

    smashparticle_create(smash, x * 16 + 8, y * 16 + 8);
    level->add(level, &smash->entity);

    TextParticle* text = new(TextParticle);
    String txt = string_value_of(dmg);
    textparticle_create(text, txt, x * 16 + 8, y * 16 + 8, color_get4(-1, 500, 500, 500));
    level->add(level, &text->entity);

    if (damage >= 20) {
        count = random->next_int(random, 2) + 1;

        for (int i = 0; i < count; ++i) {
            Item res;
            ItemEntity* ent = new(ItemEntity);

            resourceitem_create(&res, &resource_wood);

            int xx = x * 16 + random->next_int(random, 10) + 3;
            int yy = y * 16 + random->next_int(random, 10) + 3;

            itementity_create(ent, res, xx, yy);
            level->add(level, &ent->entity);
        }

        count = random->next_int(random, random->next_int(random, 4) + 1);

        for (int i = 0; i < count; ++i) {
            Item res;
            ItemEntity* ent = new(ItemEntity);

            resourceitem_create(&res, &resource_acorn);

            int xx = x * 16 + random->next_int(random, 10) + 3;
            int yy = y * 16 + random->next_int(random, 10) + 3;

            itementity_create(ent, res, xx, yy);
            level->add(level, &ent->entity);
        }

        level->set_tile(level, x, y, tile_tiles[TILE_GRASS], 0);

    } else {
        level->set_data(level, x, y, damage);
    }
}


/* A mob's damage comes in through the same path as the axe's. */
PUBLIC OVERRIDE void treetile_hurt(Tile* this, Level* level, int x, int y, Mob* source, int dmg, int attackDir) {
    (void) source;
    (void) attackDir;

    treetile_hurt_dmg(this, level, x, y, dmg);
}


/* Draws the canopy, with bark where the neighbours form the trunk. */
PUBLIC OVERRIDE void treetile_render(Tile* this, Screen* screen, Level* level, int x, int y) {
    int col = color_get4(10, 30, 151, level->grassColor);
    int barkCol1 = color_get4(10, 30, 430, level->grassColor);
    int barkCol2 = color_get4(10, 30, 320, level->grassColor);

    boolean u = level->get_tile(level, x, y - 1) == this;
    boolean l = level->get_tile(level, x - 1, y) == this;
    boolean r = level->get_tile(level, x + 1, y) == this;
    boolean d = level->get_tile(level, x, y + 1) == this;

    boolean ul = level->get_tile(level, x - 1, y - 1) == this;
    boolean ur = level->get_tile(level, x + 1, y - 1) == this;
    boolean dl = level->get_tile(level, x - 1, y + 1) == this;
    boolean dr = level->get_tile(level, x + 1, y + 1) == this;

    if (u && ul && l) {
        screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(7, 7), col, 0);
    } else {
        screen->render(screen, x * 16 + 0, y * 16 + 0, SPRITE(6, 6), col, 0);
    }

    if (u && ur && r) {
        screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(7, 8), barkCol2, 0);
    } else {
        screen->render(screen, x * 16 + 8, y * 16 + 0, SPRITE(7, 6), col, 0);
    }

    if (d && dl && l) {
        screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(7, 8), barkCol2, 0);
    } else {
        screen->render(screen, x * 16 + 0, y * 16 + 8, SPRITE(6, 7), barkCol1, 0);
    }

    if (d && dr && r) {
        screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(7, 7), col, 0);
    } else {
        screen->render(screen, x * 16 + 8, y * 16 + 8, SPRITE(7, 9), barkCol2, 0);
    }
}


/* Heals one point of accumulated damage per tick, if any is left. */
PUBLIC OVERRIDE void treetile_tick(Tile* this, Level* level, int xt, int yt) {
    (void) this;

    int damage = level->get_data(level, xt, yt);

    /*
     * Java: `if (damage > 0)`. Not `if (damage)`: the data byte is signed
     * in both versions, so a negative value (a tile whose data was set
     * past 127) would otherwise keep decrementing here, wrapping around
     * instead of staying where it is.
     */
    if (damage > 0) {
        level->set_data(level, xt, yt, damage - 1);
    }
}


/* The axe fells it: damage proportional to the tool's level. */
PUBLIC OVERRIDE boolean treetile_interact(Tile* this, Level* level, int xt, int yt, Player* player, Item* item, int attackDir) {
    (void) attackDir;

    if (item->id == ITEM_TOOL) {
        if (item->add.tool.type == TOOL_AXE) {
            if (player_pay_stamina(player, 4 - item->add.tool.level)) {
                int dmg = this->random.next_int(&this->random, 10) + item->add.tool.level * 5 + 10;

                treetile_hurt_dmg(this, level, xt, yt, dmg);
                return true;
            }
        }
    }

    return false;
}
