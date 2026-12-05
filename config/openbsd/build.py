#!/usr/bin/env python3
# =============================================================================
# config/openbsd/build.py -- OpenBSD platform orchestrator (SDL3 only)
#
# Mirrors the OpenBSD targets of the release matrix:
#
#   openbsd-x64     OpenBSD x86_64 (amd64), base Clang (cc), SDL3
#   openbsd-arm64   OpenBSD aarch64 (arm64), base Clang (cc), SDL3
#
# Install prerequisites on OpenBSD:
#   pkg_add gmake sdl3 python3
#
# Result:
#   dist/minicraft_<v>_openbsd-x64.zip
#   dist/minicraft_<v>_openbsd-arm64.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
is_openbsd = host.family == "openbsd"

variants = [
    Variant(
        "openbsd-x64",
        "OpenBSD x86_64 (amd64), Clang, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=is_openbsd and host.arch == "x64",
        unavailable="" if (is_openbsd and host.arch == "x64") else (
            "OpenBSD x86_64 host required (this host is %s)" % host.describe()
        ),
        skip_hint="run on OpenBSD x86_64 (or use CI)"),
    Variant(
        "openbsd-arm64",
        "OpenBSD aarch64 (arm64), Clang, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=is_openbsd and host.arch == "arm64",
        unavailable="" if (is_openbsd and host.arch == "arm64") else (
            "OpenBSD arm64 host required (this host is %s)" % host.describe()
        ),
        skip_hint="run on OpenBSD arm64 (or use CI)"),
]

platform = Platform(
    name="openbsd",
    zip_tag="openbsd",
    variants=variants,
    hosts=("openbsd",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
