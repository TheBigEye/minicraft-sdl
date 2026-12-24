/*
 * tool_type.h - The tool kinds (Java: com.mojang.ld22.item.ToolType).
 */
#ifndef ITEM_TOOL_TYPE_H_
#define ITEM_TOOL_TYPE_H_ 1

#include "../utils/javalang.h"

/* The five tool kinds; the values double as sprite offsets. */
typedef enum ToolType {
    TOOL_SHOVEL = 0,
    TOOL_HOE = 1,
    TOOL_SWORD = 2,
    TOOL_PICKAXE = 3,
    TOOL_AXE = 4
} ToolType;

/* Short display name for a tool kind. Java: ToolType.getName() */
PUBLIC const char* tooltype_get_name(ToolType type);

#endif /* ITEM_TOOL_TYPE_H_ */
