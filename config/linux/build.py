#!/usr/bin/env python3
# =============================================================================
# config/linux/build.py -- Linux platform orchestrator (SDL3 only, static SDL3)
#
# Mirrors the 5 Linux targets of the release matrix (all variants use FB=1 so
# the same binary supports X11, Wayland and headless KMSDRM/framebuffer):
#
#   linux-x64      x86_64   (gcc / x86_64-linux-gnu-gcc,      static SDL3, FB=1)
#   linux-x86      i686     (gcc -m32 / i686-linux-gnu-gcc,   static SDL3, FB=1)
#   linux-arm64    aarch64  (gcc / aarch64-linux-gnu-gcc,     static SDL3, FB=1)
#   linux-armv7    armv7hf  (gcc / arm-linux-gnueabihf-gcc,   static SDL3, FB=1)
#   linux-riscv64  riscv64  (gcc / riscv64-linux-gnu-gcc,     static SDL3, FB=1)
#
# Each buildable variant compiles static libSDL3.a from source into local/ so
# the resulting binaries carry zero runtime libSDL3.so dependency.
# Result:
#   dist/minicraft_<v>_linux-x64.zip
#   dist/minicraft_<v>_linux-x86.zip
#   dist/minicraft_<v>_linux-arm64.zip
#   dist/minicraft_<v>_linux-armv7.zip
#   dist/minicraft_<v>_linux-riscv64.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main, has  # noqa: E402

host = Host.detect()


def pick_linux_variant(vid, desc, target_arch, cross_cc, install_hint,
                       allow_m32=False):
    """Resolve the compiler for one Linux target on the current host."""
    if host.arch == target_arch:
        cc = ["gcc"]
        unavail = "" if has("gcc") else "gcc not found"
        return Variant(
            vid, desc, cc=cc, sdl=3, args="FB=1", ext="",
            native=True, force_local_sdl=True,
            unavailable=unavail, skip_hint="install gcc")

    if allow_m32 and host.arch == "x64":
        return Variant(
            vid, desc, cc=["gcc", "-m32"], sdl=3, args="FB=1", ext="",
            requires=("multilib",), force_local_sdl=True,
            skip_hint=install_hint)

    unavail = "" if has(cross_cc) else ("%s not found (%s)" % (cross_cc, install_hint))
    return Variant(
        vid, desc, cc=[cross_cc], sdl=3, args="FB=1", ext="",
        force_local_sdl=True, unavailable=unavail, skip_hint=install_hint)


variants = [
    pick_linux_variant(
        "linux-x64", "Linux x86_64, glibc, static SDL3, framebuffer",
        "x64", "x86_64-linux-gnu-gcc",
        "install gcc-x86-64-linux-gnu on Debian/Ubuntu"),
    pick_linux_variant(
        "linux-x86", "Linux i686, glibc, static SDL3, framebuffer",
        "i686", "i686-linux-gnu-gcc",
        "install gcc-multilib on Debian/Ubuntu",
        allow_m32=True),
    pick_linux_variant(
        "linux-arm64", "Linux aarch64, glibc, static SDL3, framebuffer",
        "arm64", "aarch64-linux-gnu-gcc",
        "install gcc-aarch64-linux-gnu on Debian/Ubuntu"),
    pick_linux_variant(
        "linux-armv7", "Linux armv7hf (Raspberry Pi 32-bit), glibc, static SDL3, framebuffer",
        "arm", "arm-linux-gnueabihf-gcc",
        "install gcc-arm-linux-gnueabihf on Debian/Ubuntu"),
    pick_linux_variant(
        "linux-riscv64", "Linux riscv64, glibc, static SDL3, framebuffer",
        "riscv64", "riscv64-linux-gnu-gcc",
        "install gcc-riscv64-linux-gnu on Debian/Ubuntu"),
]

platform = Platform(
    name="linux",
    zip_tag="linux",
    variants=variants,
    hosts=("linux",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
