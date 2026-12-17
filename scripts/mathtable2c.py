#!/usr/bin/env python3
"""
mathtable2c.py - Generate the sine table that utils/fastmath.c compiles in.

Why a table
-----------
sin() and cos() are the most expensive calls left in the 3D view. The aerial
sea shading evaluates three sines per pixel (world3d_surface_aerial_color is
called once for every pixel of the lower half of the view) and the sky two
more, so a single frame can issue around 100.000 calls. With an FPU that is
7 ns each; on FreeDOS, where the DPMI host provides no x87 emulation and every
double operation becomes a run-time helper, the difference is far larger.

A table lookup plus one linear interpolation needs five floating point
operations and no argument reduction, so it is still ~2.6x faster than libm
sin() on a machine WITH an FPU, and the win grows on the machines that have
none.

What it emits
-------------
source/extern/math_data.h: ONE COMPLETE PERIOD of sine as float samples,
    table[i] = sin(i * 2*pi / N)

Cosine is deliberately not stored: cos(x) == sin(x + pi/2) exactly, and over a
full period that is the index shift N/4. utils/fastmath.h does it with an
integer add, so two tables would be the same information twice - 8 KB instead
of 4 KB, and 4 KB is what a 486 holds in its L1 cache.

Usage
-----
    python3 scripts/mathtable2c.py source/extern/math_data.h [--size 1024]

The size must be a power of two (the index is wrapped with a mask) and a
multiple of four (cos shifts the index by a quarter period). It also has to
match FASTMATH_TABLE_SIZE in source/utils/fastmath.h: if it does not, the
generated file fails to compile on purpose, so the two can never drift apart.
"""

import math
import os
import struct
import sys

# Values per line in the generated C array.
VALUES_PER_LINE = 8

# Must match FASTMATH_TABLE_SIZE in source/utils/fastmath.h.
DEFAULT_SIZE = 1024


def as_float32(x):
    """Round a Python double to the nearest IEEE-754 single, as C will."""
    return struct.unpack("<f", struct.pack("<f", x))[0]


def format_float(x):
    """C literal for a float, with the tightest text that round-trips.

    %.9g is enough to identify a float32 exactly, and the trailing 'f' keeps
    the compiler from reading the literal as a double and narrowing it.
    """
    text = "%.9g" % x
    if not any(c in text for c in ".eE"):
        text += ".0"
    return text + "f"


def lerp_error(values, size):
    """Worst absolute error of the table plus linear interpolation.

    Computed here rather than trusted: it is the number that goes in the
    comment of the generated file, and the reason the table is this size.
    """
    step = 2.0 * math.pi / size
    worst = 0.0
    samples = 40000
    for s in range(samples):
        x = (s + 0.5) / samples * 2.0 * math.pi
        t = x / step
        i = int(t) % size
        frac = t - int(t)
        approx = values[i] + (values[(i + 1) % size] - values[i]) * frac
        err = abs(approx - math.sin(x))
        if err > worst:
            worst = err
    return worst


def generate(out_path, size):
    if size < 8 or size & (size - 1) != 0 or size % 4 != 0:
        raise ValueError("size must be a power of two and a multiple of four")

    step = 2.0 * math.pi / size
    values = [as_float32(math.sin(i * step)) for i in range(size)]
    worst = lerp_error(values, size)

    lines = []
    for i in range(0, len(values), VALUES_PER_LINE):
        chunk = values[i : i + VALUES_PER_LINE]
        lines.append("\t" + ", ".join(format_float(v) for v in chunk) + ",")
    if lines:
        lines[-1] = lines[-1].rstrip(",")  # drop trailing comma (valid C99 anyway)

    header = (
        "/* GENERATED FILE - DO NOT EDIT.\n"
        " * Produced by scripts/mathtable2c.py: one complete period of sine,\n"
        " * %d float samples over [0, 2*pi), table[i] = sin(i * 2*pi / %d).\n"
        " *\n"
        " * Cosine is deliberately absent: cos(x) == sin(x + pi/2) exactly, and\n"
        " * over a full period that is a shift of %d entries, so utils/fastmath.h\n"
        " * reaches it with an integer add and the whole table stays at %d KB -\n"
        " * 4 KB is what a 486 keeps in L1 while the renderer streams pixels.\n"
        " *\n"
        " * Linear interpolation between neighbours brings the worst-case error\n"
        " * down to %.2e over the whole period, which is a thousandth of a pixel\n"
        " * at the edge of the 288-pixel viewport.\n"
        " *\n"
        " * Included by source/utils/fastmath.c and by nothing else: the array\n"
        " * below is not static, so exactly one object file must own it.\n"
        " */\n"
        "#include \"../utils/fastmath.h\"\n"
        "\n"
        "/* A stale table must never compile: this fails if FASTMATH_TABLE_SIZE\n"
        " * and the size this file was generated with disagree. */\n"
        "typedef char fastmath_data_size_check\n"
        "    [(%d == FASTMATH_TABLE_SIZE) ? 1 : -1];\n"
        "\n"
        "const float fastmath_sin_table[FASTMATH_TABLE_SIZE] = {\n"
        "%s\n"
        "};\n"
        % (size, size, size // 4, size * 4 // 1024, worst, size, "\n".join(lines))
    )

    out_dir = os.path.dirname(out_path)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    with open(out_path, "w", newline="\n") as f:
        f.write(header)

    print("mathtable2c: %s (%d entradas, %d KB, error maximo con interpolacion %.2e)"
          % (out_path, size, size * 4 // 1024, worst))


def main(argv):
    positional = []
    size = DEFAULT_SIZE
    i = 1
    while i < len(argv):
        arg = argv[i]
        if arg == "--size":
            i += 1
            if i >= len(argv):
                print(__doc__)
                return 1
            size = int(argv[i])
        elif arg.startswith("--size="):
            size = int(arg.split("=", 1)[1])
        else:
            positional.append(arg)
        i += 1

    if len(positional) != 1:
        print(__doc__)
        return 1
    generate(positional[0], size)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
