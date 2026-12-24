/*
 * tool_item.h - The tool item (Java: com.mojang.ld22.item.ToolItem):
 *               shovel, hoe, sword, pickaxe and axe, in five material
 *               tiers.
 */
#ifndef ITEM_TOOL_ITEM_H_
#define ITEM_TOOL_ITEM_H_ 1

#include "../utils/javalang.h"
#include "item.h"
#include "tool_type.h"

/* Sprite color per material tier.
 * Java: `private static final int[] TOOLITEM_LEVEL_COLORS` */
extern const int TOOLITEM_LEVEL_COLORS[];
/* Display name per material tier.
 * Java: `private static final String[] TOOLITEM_LEVEL_NAMES` */
extern const char* TOOLITEM_LEVEL_NAMES[];
/* How many material tiers there are. Java: `public static final int TOOLITEM_MAX_LEVEL` */
extern const int TOOLITEM_MAX_LEVEL;

/* Constructor: Java: ToolItem(ToolType type, int level) */
PUBLIC void toolitem_create(Item* this, ToolType type, int level);

/* Java: ToolItem.getColor() */
PUBLIC int toolitem_get_color(Item* this);

/* Java: ToolItem.getSprite() */
PUBLIC SpritePx toolitem_get_sprite(Item* this);

/* Java: ToolItem.renderIcon(Screen, int, int) */
PUBLIC void toolitem_render_icon(Item* this, Screen* screen, int x, int y);

/* Java: ToolItem.renderInventory(Screen, int, int) */
PUBLIC void toolitem_render_inventory(Item* this, Screen* screen, int x, int y);

/*
 * Composes "Material Type", for example "Iron Pickaxe".
 * Java: ToolItem.getName(), which returns a String; the port writes into
 * `buf` instead, so that no caller has to free it.
 */
PUBLIC void toolitem_get_name(Item* this, char* buf, size_t size);

/* Random attack damage bonus depending on tool type and level.
 * Java: ToolItem.getAttackDamageBonus(Entity) */
PUBLIC int toolitem_get_attack_damage_bonus(Item* this, Entity* e);

/* Tools only stack with an identical type and level.
 * Java: ToolItem.matches(Item) */
PUBLIC boolean toolitem_matches(Item* this, Item* item);

#endif /* ITEM_TOOL_ITEM_H_ */
