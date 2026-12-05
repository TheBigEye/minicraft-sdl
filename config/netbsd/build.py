#!/usr/bin/env python3
# =============================================================================
# config/netbsd/build.py -- NetBSD platform orchestrator (SDL3 only)
#
# Mirrors the NetBSD target of the release matrix:
#
#   netbsd-x64   NetBSD x86_64 (amd64), base GCC (cc), SDL3
#
# Install prerequisites on NetBSD (ensure /usr/pkg/bin is in PATH):
#   pkg_add -uu gmake pkgconf SDL3 python3
#
# Result:
#   dist/minicraft_<v>_netbsd-x64.zip
# =============================================================================

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import Host, Platform, Variant, engine_main  # noqa: E402

host = Host.detect()
is_netbsd = host.family == "netbsd"

variants = [
    Variant(
        "netbsd-x64",
        "NetBSD x86_64 (amd64), GCC, SDL3",
        cc=["cc"], sdl=3, ext="",
        native=is_netbsd and host.arch == "x64",
        unavailable="" if (is_netbsd and host.arch == "x64") else (
            "NetBSD x86_64 host required (this host is %s)" % host.describe()
        ),
        skip_hint="run on NetBSD x86_64 (or use CI)"),
]

platform = Platform(
    name="netbsd",
    zip_tag="netbsd",
    variants=variants,
    hosts=("netbsd",),
)

if __name__ == "__main__":
    engine_main(platform, sys.argv[1:])
