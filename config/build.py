#!/usr/bin/env python3
# =============================================================================
# build.py -- "make run": build for the CURRENT machine and run the game.
#
# Picks the platform from the host family and forwards to its orchestrator:
#   linux   -> config/linux/build.py
#   darwin  -> config/mac/build.py
#   msys2   -> config/win/build.py
#   freebsd -> config/freebsd/build.py
#   openbsd -> config/openbsd/build.py
#   netbsd  -> config/netbsd/build.py
# All engine options pass through unchanged (--variants, --keep-local, ...).
# =============================================================================

import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from engine import Host, die  # noqa: E402

host = Host.detect()
if host.family == "haiku":
    sys.exit(subprocess.call([sys.executable, os.path.join(HERE, "alternative.py"),
                              "haiku", "--run"] + sys.argv[1:]))
target = {
    "linux": "linux",
    "darwin": "mac",
    "msys2": "win",
    "freebsd": "freebsd",
    "openbsd": "openbsd",
    "netbsd": "netbsd",
}.get(host.family)

if target is None:
    die("cannot auto-pick a platform for host %s -- use "
        "'make linux|win|mac|freebsd|openbsd|netbsd' from the machine that builds it."
        % host.family)

rc = subprocess.call([sys.executable, os.path.join(HERE, target, "build.py")]
                     + ["--run"] + sys.argv[1:])
sys.exit(rc)
