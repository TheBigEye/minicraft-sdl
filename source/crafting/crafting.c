/*
 * crafting.c - The recipe tables
 *              (Java: com.mojang.ld22.crafting.Crafting).
 *
 * Registers every vanilla recipe: furniture and wood/rock tools at the
 * workbench, iron/gold/gem tools at the anvil, smelting at the furnace and
 * bread at the oven.
 */
#include "crafting.h"

#include <stdlib.h>

#include "../utils/javalang.h"
#include "../utils/array_list.h"
#include "recipe.h"

/* Java: `public static final List<Recipe> crafting_anvilRecipes`, and so on. */
ArrayList crafting_anvilRecipes = {0};
ArrayList crafting_ovenRecipes = {0};
ArrayList crafting_furnaceRecipes = {0};
ArrayList crafting_workbenchRecipes = {0};


/* Creates the four lists and fills them with every vanilla recipe.
 * Java: the static initializer of class Crafting. */
PUBLIC void crafting_init(void) {
    arraylist_create(&crafting_anvilRecipes);
    arraylist_create(&crafting_ovenRecipes);
    arraylist_create(&crafting_furnaceRecipes);
    arraylist_create(&crafting_workbenchRecipes);

    /* --- furniture --- */

    Recipe* recipe = new(Recipe);

    furniturerecipe_create(recipe, ENTITY_LANTERN);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_slime, 10);
    recipe_add_cost(recipe, &resource_glass, 4);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    furniturerecipe_create(recipe, ENTITY_OVEN);
    recipe_add_cost(recipe, &resource_stone, 15);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    furniturerecipe_create(recipe, ENTITY_FURNACE);
    recipe_add_cost(recipe, &resource_stone, 20);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    furniturerecipe_create(recipe, ENTITY_WORKBENCH);
    recipe_add_cost(recipe, &resource_wood, 20);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    furniturerecipe_create(recipe, ENTITY_CHEST);
    recipe_add_cost(recipe, &resource_wood, 20);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    furniturerecipe_create(recipe, ENTITY_ANVIL);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    /* --- wood tools (tier 0) --- */

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SWORD, 0);
    recipe_add_cost(recipe, &resource_wood, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_AXE, 0);
    recipe_add_cost(recipe, &resource_wood, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_HOE, 0);
    recipe_add_cost(recipe, &resource_wood, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_PICKAXE, 0);
    recipe_add_cost(recipe, &resource_wood, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SHOVEL, 0);
    recipe_add_cost(recipe, &resource_wood, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    /* --- rock tools (tier 1) --- */

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SWORD, 1);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_stone, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_AXE, 1);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_stone, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_HOE, 1);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_stone, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_PICKAXE, 1);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_stone, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SHOVEL, 1);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_stone, 5);
    crafting_workbenchRecipes.add(&crafting_workbenchRecipes, recipe);

    /* --- iron tools (tier 2) --- */

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SWORD, 2);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_AXE, 2);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_HOE, 2);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_PICKAXE, 2);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SHOVEL, 2);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_ironIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    /* --- gold tools (tier 3) --- */

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SWORD, 3);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_goldIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_AXE, 3);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_goldIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_HOE, 3);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_goldIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_PICKAXE, 3);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_goldIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SHOVEL, 3);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_goldIngot, 5);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    /* --- gem tools (tier 4) --- */

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SWORD, 4);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_gem, 50);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_AXE, 4);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_gem, 50);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_HOE, 4);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_gem, 50);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_PICKAXE, 4);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_gem, 50);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    recipe = new(Recipe);
    toolrecipe_create(recipe, TOOL_SHOVEL, 4);
    recipe_add_cost(recipe, &resource_wood, 5);
    recipe_add_cost(recipe, &resource_gem, 50);
    crafting_anvilRecipes.add(&crafting_anvilRecipes, recipe);

    /* --- furnace --- */

    recipe = new(Recipe);
    resourcerecipe_create(recipe, &resource_ironIngot);
    recipe_add_cost(recipe, &resource_ironOre, 4);
    recipe_add_cost(recipe, &resource_coal, 1);
    crafting_furnaceRecipes.add(&crafting_furnaceRecipes, recipe);

    recipe = new(Recipe);
    resourcerecipe_create(recipe, &resource_goldIngot);
    recipe_add_cost(recipe, &resource_goldOre, 4);
    recipe_add_cost(recipe, &resource_coal, 1);
    crafting_furnaceRecipes.add(&crafting_furnaceRecipes, recipe);

    recipe = new(Recipe);
    resourcerecipe_create(recipe, &resource_glass);
    recipe_add_cost(recipe, &resource_sand, 4);
    recipe_add_cost(recipe, &resource_coal, 1);
    crafting_furnaceRecipes.add(&crafting_furnaceRecipes, recipe);

    /* --- oven --- */

    recipe = new(Recipe);
    resourcerecipe_create(recipe, &resource_bread);
    recipe_add_cost(recipe, &resource_wheat, 4);
    crafting_ovenRecipes.add(&crafting_ovenRecipes, recipe);
}


/* Frees every recipe, and its cost items, in all four lists. */
PUBLIC void crafting_free(void) {
    for (int i = 0; i < crafting_anvilRecipes.size; ++i) {
        recipe_free(crafting_anvilRecipes.elements[i]);
        delete(crafting_anvilRecipes.elements[i]);
    }
    crafting_anvilRecipes.free(&crafting_anvilRecipes);

    for (int i = 0; i < crafting_ovenRecipes.size; ++i) {
        recipe_free(crafting_ovenRecipes.elements[i]);
        delete(crafting_ovenRecipes.elements[i]);
    }
    crafting_ovenRecipes.free(&crafting_ovenRecipes);

    for (int i = 0; i < crafting_furnaceRecipes.size; ++i) {
        recipe_free(crafting_furnaceRecipes.elements[i]);
        delete(crafting_furnaceRecipes.elements[i]);
    }
    crafting_furnaceRecipes.free(&crafting_furnaceRecipes);

    for (int i = 0; i < crafting_workbenchRecipes.size; ++i) {
        recipe_free(crafting_workbenchRecipes.elements[i]);
        delete(crafting_workbenchRecipes.elements[i]);
    }
    crafting_workbenchRecipes.free(&crafting_workbenchRecipes);
}
