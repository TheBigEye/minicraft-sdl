/*
 * color.c - Function wrapper over the GETCOLOR macro, so any translation unit
 *           can pack a color without having the macro in scope.
 *
 * It is deliberately not `inline`: a plain `inline` definition in a .c file
 * carries no external definition under C99, so the callers in other
 * translation units would only link by luck. color_get4() is different: it is
 * a static inline in color.h, so every caller gets its own copy and the
 * constant arguments fold at compile time.
 */
#include "color.h"

/* Palette index for one shade triple (the macro, wrapped as a function). */
PUBLIC int color_get(int d) {
    return GETCOLOR(d);
}
