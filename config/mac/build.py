#!/usr/bin/env python3
# =============================================================================
# config/mac/build.py -- macOS platform orchestrator (SDL3 only)
#
# Mirrors the macOS targets of the release matrix:
#
#   mac-arm64   Apple Silicon (arm64), Apple clang (cc), SDL3
#
# SDL3 comes from Homebrew (brew install sdl3) when present; otherwise the
# engine builds SDL3 from source into local/ (CMake is downloaded to local/
# as well when missing). Result: dist/minicraft_<v>_mac-arm64.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
n = host.family == "darwin"

variants = [
    Variant(
        "mac-arm64",
        "macOS arm64 (Apple Silicon), Apple clang, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=n,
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
