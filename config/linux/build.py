#!/usr/bin/env python3
# =============================================================================
# config/linux/build.py -- Linux platform orchestrator (SDL3 only)
#
# Mirrors the Linux targets of the release matrix (all variants use FB=1, the
# framebuffer/KMSDRM driver, so the same binary runs headless on bare metal):
#
#   linux-x64   gcc,      SDL3, FB=1
#   linux-x86   gcc -m32, SDL3, FB=1   (32-bit, needs multilib)
#
# What is missing (SDL3) is resolved here: system first, then the source is
# downloaded into local/ and built for that compiler.
# Result: dist/minicraft_<v>_linux-x64.zip, dist/minicraft_<v>_linux-x86.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Platform, Variant, engine_main  # noqa: E402

variants = [
    Variant("linux-x64", "Linux x86_64, glibc, SDL3, framebuffer",
            cc=["gcc"], sdl=3, args="FB=1", ext="", native=True),
    Variant("linux-x86", "Linux i686, glibc, SDL3, framebuffer",
            cc=["gcc", "-m32"], sdl=3, args="FB=1", ext="",
            requires=("multilib",), link_check=True,
            skip_hint="needs a 32-bit (i386) toolchain: gcc-multilib on Debian/Ubuntu"),
]

platform = Platform(
    name="linux",
    zip_tag="linux",
    variants=variants,
    hosts=("linux",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
