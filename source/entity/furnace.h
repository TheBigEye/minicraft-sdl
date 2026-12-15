/*
 * furnace.h - The Furnace: smelting station, ores into ingots
 *             (Java: com.mojang.ld22.entity.Furnace).
 */
#ifndef ENTITY_FURNACE_H_
#define ENTITY_FURNACE_H_ 1

#include "furniture.h"

#include "../utils/javalang.h"

/* A furnace adds nothing to Furniture but its use(), so it is an alias. */
typedef Furniture Furnace;

struct Player;

/* Constructor. Java: Furnace() */
PUBLIC void furnace_create(Furnace* this);

/* Java: Furnace.use(Player, int) */
PUBLIC OVERRIDE boolean furnace_use(Furnace* this, struct Player* player, int attackDir);

#endif /* ENTITY_FURNACE_H_ */
