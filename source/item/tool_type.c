/*
 * tool_type.c - The tool kinds (Java: com.mojang.ld22.item.ToolType).
 */
#include "tool_type.h"

#include "../utils/javalang.h"


/* Java: ToolType.getName(). The short name shown after the material, so
 * that a level 2 pickaxe reads "Iron Pickaxe". */
PUBLIC const char* tooltype_get_name(ToolType type) {
    switch (type) {
        case TOOL_SHOVEL:
            return "Shovel";
        case TOOL_HOE:
            return "Hoe";
        case TOOL_SWORD:
            return "Sword";
        case TOOL_PICKAXE:
            return "Pickaxe";
        case TOOL_AXE:
            return "Axe";
        default:
            return "";
    }
}
