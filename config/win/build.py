#!/usr/bin/env python3
# =============================================================================
# config/win/build.py -- Windows platform orchestrator
#
# Mirrors the Windows half of the release matrix (6 variants):
#
#   ucrt64-sdl1/2/3   x86_64, UCRT runtime
#   mingw32-sdl1/2/3  i686,   classic MinGW (MSYS2 MINGW32)
#
# Compilers are resolved from the host:
#   - MSYS2 UCRT64 environment  -> native gcc (x64 UCRT)
#   - MSYS2 MINGW32 environment -> native gcc (i686)
#   - Linux                     -> the mingw-w64 cross compilers
#     (x86_64-w64-mingw32ucrt-gcc / i686-w64-mingw32-gcc)
#   - anything else             -> the affected variants are skipped, with a
#     hint (install MSYS2 or the cross packages)
#
# SDL the toolchain cannot see is built from source into local/ (same pins
# as the CI). Result: dist/minicraft_<v>_exe.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main, has  # noqa: E402

host = Host.detect()

UCRT_NATIVE = ("UCRT64", "CLANG64")
MINGW32_NATIVE = ("MINGW32", "CLANG32")
UCRT_HINT = ("needs the UCRT64 toolchain: an MSYS2 UCRT64 shell, or on Linux "
             "the package providing x86_64-w64-mingw32ucrt-gcc "
             "(gcc-mingw-w64-x86-64-ucrt)")
MINGW32_HINT = ("needs the MINGW32 (i686) toolchain: an MSYS2 MINGW32 shell, "
                "or on Linux the package providing i686-w64-mingw32-gcc "
                "(gcc-mingw-w64-i686)")


def ucrt_cc():
    if host.family == "msys2" and host.msystem in UCRT_NATIVE:
        return ["gcc"]
    if host.family == "linux" and has("x86_64-w64-mingw32ucrt-gcc"):
        return ["x86_64-w64-mingw32ucrt-gcc"]
    return None


def mingw32_cc():
    if host.family == "msys2" and host.msystem in MINGW32_NATIVE:
        return ["gcc"]
    if host.family == "linux" and has("i686-w64-mingw32-gcc"):
        return ["i686-w64-mingw32-gcc"]
    return None


variants = []
for sdl in (2, 1, 3):
    for prefix, desc, ccfn, hint, native in (
            ("ucrt64", "Windows x64, UCRT", ucrt_cc, UCRT_HINT,
             host.family == "msys2" and host.msystem in UCRT_NATIVE),
            ("mingw32", "Windows i686, MinGW", mingw32_cc, MINGW32_HINT,
             host.family == "msys2" and host.msystem in MINGW32_NATIVE)):
        cc = ccfn()
        variants.append(Variant(
            "%s-sdl%d" % (prefix, sdl),
            "%s, SDL %s" % (desc, "1.2" if sdl == 1 else sdl),
            cc=cc or [], sdl=sdl, ext="exe", native=native,
            unavailable="" if cc else hint, skip_hint=hint))

platform = Platform(
    name="win",
    zip_tag="exe",
    variants=variants,
    hosts=("msys2", "linux"),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
