/*
 * fastmath.c - Owns the generated sine table (see utils/fastmath.h).
 *
 * This file exists for one reason: source/extern/math_data.h defines
 * `fastmath_sin_table` without `static`, so the array has to be compiled into
 * exactly one object file. Everything else - the index arithmetic, the
 * interpolation, the quarter-period shift that turns sine into cosine - lives
 * in the header as `inline`, because those callers run per pixel and cannot
 * afford a call across translation units.
 *
 * The header is committed to the repository (like icons_data.c and
 * sound_data.c), so a build on a host without python3 still works: the copy in
 * the tree is simply used. Regenerate it after a fresh checkout with
 *
 *     make assets
 *
 * or directly, to also print the resulting interpolation error:
 *
 *     python3 scripts/mathtable2c.py source/extern/math_data.h
 */
#include "fastmath.h"

#include "../extern/math_data.h"
