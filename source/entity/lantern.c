/*
 * lantern.c - The Lantern furniture
 *             (Java: com.mojang.ld22.entity.Lantern).
 *
 * A placeable light source: its only addition over plain Furniture is a
 * light radius of 8, lighting up caves and the night around it. The flame
 * flickers: now and then the light is one unit smaller or larger.
 */
#include "lantern.h"

#include <stdlib.h>
#include <string.h>

#include "../gfx/color.h"


/*
 * The flicker's own source of numbers. C-only: in Java it is the lantern's
 * `random`, shared with the rest of its game, but the light radius is asked
 * for once per frame to draw it, so drawing more frames would draw different
 * numbers out of the same stream. The flicker is only for the eyes and gets a
 * source of its own, the way the water's animation does.
 */
STATIC Random lantern_flicker;
STATIC boolean lantern_flickerReady = false;

/*
 * Java (Minicraft Delux):
 *
 *     if (random.nextInt(50) == 0) return 7;
 *     if (random.nextInt(500) == 0) return 9;
 *     return 8;
 */
PUBLIC OVERRIDE int lantern_get_light_radius(Lantern* this) {
    (void) this;

    if (!lantern_flickerReady) {
        random_create(&lantern_flicker);
        lantern_flickerReady = true;
    }

    if (lantern_flicker.next_int(&lantern_flicker, 50) == 0) return 7;
    if (lantern_flicker.next_int(&lantern_flicker, 500) == 0) return 9;

    return 8;
}


/* Java: Lantern.getLightYShift() { return -SpriteSheet.halfSpriteSize; } */
PUBLIC OVERRIDE int lantern_get_light_y_shift(Lantern* this) {
    (void) this;

    return -4;
}


/*
 * Constructor: spawns a lantern, that is, furniture named "Lantern",
 * sprite 5, in a bright yellow palette and with the light radius coming
 * from the override above.
 */
PUBLIC void lantern_create(Lantern* this) {
    /* The name has to outlive this call: Furniture owns a heap copy of it
     * (Java: `super("Lantern")`). */
    furniture_create(this, string_new("Lantern"));

    /* Java: class Lantern extends Furniture */
    override_all(this->entity, lantern, get_light_radius, get_light_y_shift);

    this->entity.type = ENTITY_LANTERN;
    this->col = color_get4(-1, 000, 111, 555);
    this->sprite = 5;
    this->entity.xr = 3;
    this->entity.yr = 2;
}
