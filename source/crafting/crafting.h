/*
 * crafting.h - The recipe tables
 *              (Java: com.mojang.ld22.crafting.Crafting): the four station
 *              recipe lists, filled at startup.
 */
#ifndef CRAFTING_CRAFTING_H_
#define CRAFTING_CRAFTING_H_ 1

#include "../utils/javalang.h"
#include "../utils/array_list.h"

/* Tools of iron tier and above. Java: `public static List<Recipe> crafting_anvilRecipes` */
extern ArrayList crafting_anvilRecipes;
/* Food. Java: `public static List<Recipe> crafting_ovenRecipes` */
extern ArrayList crafting_ovenRecipes;
/* Smelting. Java: `public static List<Recipe> crafting_furnaceRecipes` */
extern ArrayList crafting_furnaceRecipes;
/* Furniture and low-tier tools. Java: `public static List<Recipe> crafting_workbenchRecipes` */
extern ArrayList crafting_workbenchRecipes;

/* Builds all four recipe lists. */
PUBLIC void crafting_init(void);

/* Frees every recipe and the lists themselves. */
PUBLIC void crafting_free(void);

#endif /* CRAFTING_CRAFTING_H_ */
