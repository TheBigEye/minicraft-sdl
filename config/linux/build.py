#!/usr/bin/env python3
# =============================================================================
# config/linux/build.py -- Linux platform orchestrator
#
# Mirrors the Linux half of the release matrix (all variants use FB=1, the
# framebuffer/KMSDRM driver, so the same binary runs headless on bare metal):
#
#   glibc-sdl3  gcc, SDL3   glibc-sdl2  gcc, SDL2   glibc-sdl1  gcc, SDL 1.2
#   i686-sdl3   gcc -m32, SDL3 ...      (32-bit, needs multilib)
#
# What is missing (SDL, 32-bit libraries) is resolved here: system first,
# then the source is downloaded into local/ and built for that compiler.
# Result: dist/minicraft_<v>_elf.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Platform, Variant, engine_main  # noqa: E402

variants = [
    Variant("glibc-sdl3", "Linux x86_64, glibc, SDL3, framebuffer",
            cc=["gcc"], sdl=3, args="FB=1", ext="", native=True),
    Variant("glibc-sdl2", "Linux x86_64, glibc, SDL2, framebuffer",
            cc=["gcc"], sdl=2, args="FB=1", ext="", native=True),
    Variant("glibc-sdl1", "Linux x86_64, glibc, SDL 1.2, framebuffer",
            cc=["gcc"], sdl=1, args="FB=1", ext="", native=True),
    Variant("i686-sdl3", "Linux i686, glibc, SDL3, framebuffer",
            cc=["gcc", "-m32"], sdl=3, args="FB=1", ext="",
            requires=("multilib",), link_check=True,
            skip_hint="needs a 32-bit (i386) toolchain: gcc-multilib on Debian/Ubuntu"),
    Variant("i686-sdl2", "Linux i686, glibc, SDL2, framebuffer",
            cc=["gcc", "-m32"], sdl=2, args="FB=1", ext="",
            requires=("multilib",), link_check=True,
            skip_hint="needs a 32-bit (i386) toolchain: gcc-multilib on Debian/Ubuntu"),
    Variant("i686-sdl1", "Linux i686, glibc, SDL 1.2, framebuffer",
            cc=["gcc", "-m32"], sdl=1, args="FB=1", ext="",
            requires=("multilib",), link_check=True,
            skip_hint="needs a 32-bit (i386) toolchain: gcc-multilib on Debian/Ubuntu"),
]

platform = Platform(
    name="linux",
    zip_tag="elf",
    variants=variants,
    hosts=("linux",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
