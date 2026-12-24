/*
 * item_id.h - Item type tags for the Item union.
 */
#ifndef ITEM_ITEM_ID_H_
#define ITEM_ITEM_ID_H_ 1

/* Discriminator selecting the active add.* payload in Item. */
typedef enum ItemId {
    ITEM_FURNITURE,
    ITEM_BASE,
    ITEM_POWERGLOVE,
    ITEM_RESOURCE,
    ITEM_TOOL
} ItemId;

#endif /* ITEM_ITEM_ID_H_ */
