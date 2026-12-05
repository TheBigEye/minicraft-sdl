#!/usr/bin/env python3
# =============================================================================
# config/mac/build.py -- macOS platform orchestrator (SDL3 only, static SDL3)
#
# Mirrors the macOS targets of the release matrix:
#
#   mac-arm64   Apple Silicon (arm64, macOS 11.0+), Apple clang, static SDL3
#   mac-intel   Intel x86_64  (x86_64, macOS 10.14+), Apple clang, static SDL3
#
# Both variants compile SDL3 statically from source into local/ (per-arch via
# CMAKE_OSX_ARCHITECTURES) so the resulting binaries carry zero Homebrew dylib
# dependencies. Result:
#   dist/minicraft_<v>_mac-arm64.zip
#   dist/minicraft_<v>_mac-intel.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
n = host.family == "darwin"
is_arm = n and host.arch in ("arm64", "aarch64")

variants = [
    Variant(
        "mac-arm64",
        "macOS arm64 (Apple Silicon, 11.0+), Apple clang, static SDL3",
        cc=["cc", "-arch", "arm64", "-mmacosx-version-min=11.0"],
        sdl=3, ext="",
        native=is_arm,
        force_local_sdl=True,
        unavailable="" if n else "macOS required (this host is %s)" % host.family,
        skip_hint="run this on a Mac"),
    Variant(
        "mac-intel",
        "macOS x86_64 (Intel, 10.14+), Apple clang, static SDL3",
        cc=["cc", "-arch", "x86_64", "-mmacosx-version-min=10.14"],
        sdl=3, ext="",
        native=n,
        force_local_sdl=True,
        unavailable="" if n else "macOS required (this host is %s)" % host.family,
        skip_hint="run this on a Mac"),
]

platform = Platform(
    name="mac",
    zip_tag="mac",
    variants=variants,
    hosts=("darwin",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
