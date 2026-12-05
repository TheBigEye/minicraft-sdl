#!/usr/bin/env python3
# =============================================================================
# config/win/build.py -- Windows platform orchestrator (SDL3 only)
#
# Mirrors the Windows targets of the release matrix:
#
#   win-x64     x86_64, UCRT runtime, SDL3
#   win-x86     i686,   classic MinGW (MSYS2 MINGW32), SDL3
#   win-arm64   ARM64,  CLANGARM64 / llvm-mingw, SDL3
#
# Compilers are resolved from the host:
#   - MSYS2 UCRT64 environment     -> native gcc (x64 UCRT)
#   - MSYS2 MINGW32 environment    -> native gcc (i686)
#   - MSYS2 CLANGARM64 environment -> native clang (ARM64)
#   - Linux                        -> mingw-w64 / llvm-mingw cross compilers
#     (x86_64-w64-mingw32ucrt-gcc or x86_64-w64-mingw32-gcc,
#      i686-w64-mingw32-gcc, aarch64-w64-mingw32-clang)
#   - anything else                -> the affected variants are skipped, with
#     a hint (install MSYS2 or the cross packages)
#
# SDL3 that the toolchain cannot see is built from source into local/ (same
# pin as CI). Result: dist/minicraft_<v>_win-{x64,x86,arm64}.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main, has  # noqa: E402

host = Host.detect()

UCRT_NATIVE = ("UCRT64", "CLANG64", "MINGW64")
MINGW32_NATIVE = ("MINGW32", "CLANG32")
ARM64_NATIVE = ("CLANGARM64",)

X64_HINT = ("needs a 64-bit MinGW toolchain: an MSYS2 UCRT64 shell, or on "
            "Linux x86_64-w64-mingw32ucrt-gcc / x86_64-w64-mingw32-gcc")
X86_HINT = ("needs the MINGW32 (i686) toolchain: an MSYS2 MINGW32 shell, "
            "or on Linux the package providing i686-w64-mingw32-gcc "
            "(gcc-mingw-w64-i686)")
ARM64_HINT = ("needs a Windows ARM64 toolchain: an MSYS2 CLANGARM64 shell "
              "(on Windows ARM64), or llvm-mingw (aarch64-w64-mingw32-clang)")


def x64_cc():
    if host.family == "msys2" and host.msystem in UCRT_NATIVE:
        return ["clang"] if host.msystem == "CLANG64" else ["gcc"]
    if host.family == "linux":
        if has("x86_64-w64-mingw32ucrt-gcc"):
            return ["x86_64-w64-mingw32ucrt-gcc"]
        if has("x86_64-w64-mingw32-gcc"):
            return ["x86_64-w64-mingw32-gcc"]
        if has("x86_64-w64-mingw32-clang"):
            return ["x86_64-w64-mingw32-clang"]
    return None


def x86_cc():
    if host.family == "msys2" and host.msystem in MINGW32_NATIVE:
        return ["clang"] if host.msystem == "CLANG32" else ["gcc"]
    if host.family == "linux":
        if has("i686-w64-mingw32-gcc"):
            return ["i686-w64-mingw32-gcc"]
        if has("i686-w64-mingw32-clang"):
            return ["i686-w64-mingw32-clang"]
    return None


def arm64_cc():
    if host.family == "msys2" and host.msystem in ARM64_NATIVE:
        return ["clang"]
    if has("aarch64-w64-mingw32-clang"):
        return ["aarch64-w64-mingw32-clang"]
    return None


variants = []
for vid, desc, ccfn, hint, native in (
        ("win-x64", "Windows x64 (UCRT), SDL3", x64_cc, X64_HINT,
         host.family == "msys2" and host.msystem in UCRT_NATIVE),
        ("win-x86", "Windows i686 (MinGW32), SDL3", x86_cc, X86_HINT,
         host.family == "msys2" and host.msystem in MINGW32_NATIVE),
        ("win-arm64", "Windows ARM64 (CLANGARM64 / llvm-mingw), SDL3",
         arm64_cc, ARM64_HINT,
         host.family == "msys2" and host.msystem in ARM64_NATIVE)):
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
