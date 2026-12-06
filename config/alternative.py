#!/usr/bin/env python3
"""Local build/zip orchestration for Haiku, RISC OS, SerenityOS and FreeDOS."""
import argparse
import subprocess
import sys
from pathlib import Path

from engine import Host, read_version

ROOT = Path(__file__).resolve().parents[1]
VARIANTS = {
    "haiku": {
        "haiku-x64": ("sh", "build-native.sh", "minicraft"),
        "haiku-x86": ("bash", "cross.sh", "minicraft"),
    },
    "serenity": {"serenity-x64": ("bash", "cross.sh", "minicraft")},
    "freedos": {"freedos-x86": ("bash", "build.sh", "MINICRFT.EXE")},
    "riscos": {"riscos-arm32": ("bash", "build.sh", "minicraft,e1f")},
}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=VARIANTS)
    parser.add_argument("--variants", help="comma-separated target selection")
    parser.add_argument("--no-zip", action="store_true")
    parser.add_argument("--run", action="store_true", help="run the native Haiku x64 variant")
    args = parser.parse_args(argv)
    host = Host.detect()
    targets = VARIANTS[args.platform]
    if args.platform == "haiku" and host.family == "haiku" and host.arch == "x64":
        available = ["haiku-x64"]
    elif host.family == "linux" and host.arch == "x64":
        available = [key for key in targets if key != "haiku-x64"]
    else:
        available = []
    selected = args.variants.split(",") if args.variants else available
    if not selected or any(key not in available for key in selected):
        parser.error(f"{host.describe()} cannot build the requested variants; "
                     f"available: {', '.join(available) or 'none'}")
    if args.run and selected != ["haiku-x64"]:
        parser.error("--run requires a native Haiku x86-64 host")
    for key in dict.fromkeys(selected):
        shell, script, exe_name = targets[key]
        subprocess.run([shell, f"config/{args.platform}/{script}"], cwd=ROOT, check=True)
        stage = ROOT / "dist" / args.platform / key
        if host.family == "linux":
            subprocess.run(["bash", "config/verify-alternative.sh", key], cwd=ROOT, check=True)
        if not args.no_zip:
            name = f"minicraft_{read_version()}_{key}"
            subprocess.run([sys.executable, "config/mkzip.py", str(stage),
                            f"dist/{name}.zip", name], cwd=ROOT, check=True)
        if args.run:
            subprocess.run([str(stage / exe_name)], cwd=stage, check=True)


if __name__ == "__main__":
    main()
