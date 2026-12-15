/*
 * lantern.h - The Lantern: furniture that lights up dark areas
 *             (Java: com.mojang.ld22.entity.Lantern).
 */
#ifndef ENTITY_LANTERN_H_
#define ENTITY_LANTERN_H_ 1

#include "furniture.h"

#include "../utils/javalang.h"

/*
 * A lantern adds nothing to Furniture but its light, so it is a plain
 * alias instead of a struct of its own.
 */
typedef Furniture Lantern;

/* Constructor. Java: Lantern() */
PUBLIC void lantern_create(Lantern* this);

/* Java: Lantern.getLightRadius() { return 8; } */
PUBLIC OVERRIDE int lantern_get_light_radius(Lantern* this);

#endif /* ENTITY_LANTERN_H_ */
