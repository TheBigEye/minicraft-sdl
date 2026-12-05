#!/usr/bin/env python3
# =============================================================================
# config/freebsd/build.py -- FreeBSD platform orchestrator (SDL3 only)
#
# Mirrors the FreeBSD targets of the release matrix:
#
#   freebsd-x64     FreeBSD x86_64 (amd64), base Clang (cc), SDL3
#   freebsd-arm64   FreeBSD aarch64 (arm64), base Clang (cc), SDL3
#
# Install prerequisites on FreeBSD:
#   pkg install gmake pkgconf sdl3 python3
#
# Result:
#   dist/minicraft_<v>_freebsd-x64.zip
#   dist/minicraft_<v>_freebsd-arm64.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
is_freebsd = host.family == "freebsd"

variants = [
    Variant(
        "freebsd-x64",
        "FreeBSD x86_64 (amd64), Clang, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=is_freebsd and host.arch == "x64",
        unavailable="" if (is_freebsd and host.arch == "x64") else (
            "FreeBSD x86_64 host required (this host is %s)" % host.describe()
        ),
        skip_hint="run on FreeBSD x86_64 (or use CI)"),
    Variant(
        "freebsd-arm64",
        "FreeBSD aarch64 (arm64), Clang, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=is_freebsd and host.arch == "arm64",
        unavailable="" if (is_freebsd and host.arch == "arm64") else (
            "FreeBSD arm64 host required (this host is %s)" % host.describe()
        ),
        skip_hint="run on FreeBSD arm64 (or use CI)"),
]

platform = Platform(
    name="freebsd",
    zip_tag="freebsd",
    variants=variants,
    hosts=("freebsd",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
