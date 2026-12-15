/*
 * recipe_id.h - Recipe kind tags for the Recipe union.
 */
#ifndef CRAFTING_RECIPE_ID_H_
#define CRAFTING_RECIPE_ID_H_ 1

/* Discriminator selecting the active add.* payload in Recipe. */
typedef enum RecipeId {
    RECIPE_FURNITURE = 1,
    RECIPE_RESOURCE,
    RECIPE_TOOL
} RecipeId;

#endif /* CRAFTING_RECIPE_ID_H_ */
