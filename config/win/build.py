#!/usr/bin/env python3
# =============================================================================
# config/win/build.py -- Windows platform orchestrator (SDL3 only)
#
# Mirrors the Windows targets of the release matrix:
#
#   win-x64   x86_64, UCRT runtime, SDL3
#   win-x86   i686,   classic MinGW (MSYS2 MINGW32), SDL3
#
# Compilers are resolved from the host:
#   - MSYS2 UCRT64 environment  -> native gcc (x64 UCRT)
#   - MSYS2 MINGW32 environment -> native gcc (i686)
#   - Linux                     -> the mingw-w64 cross compilers
#     (x86_64-w64-mingw32ucrt-gcc or x86_64-w64-mingw32-gcc /
#      i686-w64-mingw32-gcc)
#   - anything else             -> the affected variants are skipped, with a
#     hint (install MSYS2 or the cross packages)
#
# SDL3 that the toolchain cannot see is built from source into local/ (same
# pin as CI). Result: dist/minicraft_<v>_win-x64.zip, dist/minicraft_<v>_win-x86.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main, has  # noqa: E402

host = Host.detect()

UCRT_NATIVE = ("UCRT64", "CLANG64", "MINGW64")
MINGW32_NATIVE = ("MINGW32", "CLANG32")
X64_HINT = ("needs a 64-bit MinGW toolchain: an MSYS2 UCRT64 shell, or on "
            "Linux x86_64-w64-mingw32ucrt-gcc / x86_64-w64-mingw32-gcc")
X86_HINT = ("needs the MINGW32 (i686) toolchain: an MSYS2 MINGW32 shell, "
            "or on Linux the package providing i686-w64-mingw32-gcc "
            "(gcc-mingw-w64-i686)")


def x64_cc():
    if host.family == "msys2" and host.msystem in UCRT_NATIVE:
        return ["gcc"]
    if host.family == "linux":
        if has("x86_64-w64-mingw32ucrt-gcc"):
            return ["x86_64-w64-mingw32ucrt-gcc"]
        if has("x86_64-w64-mingw32-gcc"):
            return ["x86_64-w64-mingw32-gcc"]
    return None


def x86_cc():
    if host.family == "msys2" and host.msystem in MINGW32_NATIVE:
        return ["gcc"]
    if host.family == "linux" and has("i686-w64-mingw32-gcc"):
        return ["i686-w64-mingw32-gcc"]
    return None


variants = []
for vid, desc, ccfn, hint, native in (
        ("win-x64", "Windows x64 (UCRT), SDL3", x64_cc, X64_HINT,
         host.family == "msys2" and host.msystem in UCRT_NATIVE),
        ("win-x86", "Windows i686 (MinGW32), SDL3", x86_cc, X86_HINT,
         host.family == "msys2" and host.msystem in MINGW32_NATIVE)):
    cc = ccfn()
    variants.append(Variant(
        vid, desc,
        cc=cc or [], sdl=3, ext=".exe", native=native,
        unavailable="" if cc else hint, skip_hint=hint))

platform = Platform(
    name="win",
    zip_tag="win",
    variants=variants,
    hosts=("msys2", "linux"),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
