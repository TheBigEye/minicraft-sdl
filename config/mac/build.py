#!/usr/bin/env python3
# =============================================================================
# config/mac/build.py -- macOS platform orchestrator
#
# One variant for now, matching the release matrix:
#
#   mac-sdl3    the host's native arch, Apple clang (cc), SDL3
#
# SDL3 comes from Homebrew (brew install sdl3) when present; otherwise the
# engine builds SDL3 from source into local/ (CMake is downloaded to local/
# as well when missing). Result: dist/minicraft_<v>_app.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
n = host.family == "darwin"

variants = [
    Variant(
        "mac-sdl3",
        "macOS %s, Apple clang, SDL3" % (host.arch if n else "x64/arm64"),
        cc=["cc"], sdl=3, ext="",
        native=n,
        unavailable="" if n else "macOS required (this host is %s)" % host.family,
        skip_hint="run this on a Mac"),
]

platform = Platform(
    name="mac",
    zip_tag="app",
    variants=variants,
    hosts=("darwin",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
