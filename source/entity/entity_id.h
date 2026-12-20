/*
 * entity_id.h - Runtime class tags for every entity type: the C
 *              replacement for Java's instanceof checks.
 */
#ifndef ENTITY_ENTITY_ID_H_
#define ENTITY_ENTITY_ID_H_ 1

typedef enum EntityId {
    ENTITY_AIRWIZARD,
    ENTITY_ANVIL,
    ENTITY_CHEST,
    ENTITY_FURNACE,
    ENTITY_ITEMENTITY,
    ENTITY_LANTERN,
    ENTITY_OVEN,
    ENTITY_PLAYER,
    ENTITY_SLIME,
    ENTITY_SPARK,
    ENTITY_WORKBENCH,
    ENTITY_ZOMBIE,
    ENTITY_GLOWWORM,
    ENTITY_SMASHPARTICLE,
    ENTITY_TEXTPARTICLE,

    /* Value the base constructor `entity_create()` sets before the subclass
     * overwrites it: it keeps the field from being left uninitialized. */
    ENTITY_NONE
} EntityId;

#endif /* ENTITY_ENTITY_ID_H_ */
