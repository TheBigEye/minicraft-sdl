#!/usr/bin/env python3
# =============================================================================
# config/r36s/build.py -- R36S (ArkOS / dArkOS) PortMaster port orchestrator
#
# Cross-compiles an AArch64 SDL2 build against an old glibc and packs it as a
# PortMaster port:
#
#   dist/minicraft_<v>_r36s-arm64.zip
#
# Why not the linux-arm64 build: it is compiled on Ubuntu 24.04 (glibc 2.39),
# and ArkOS is Ubuntu 19.10 (glibc 2.30), where that binary cannot start.
# `zig cc` can target any glibc version from any distro, without root or
# Docker, so it is downloaded into local/ and used as the cross compiler.
#
# The game links against the console's own libSDL2 (the one patched for its
# screen and sound), so the SDL2 built here is only for headers and linking.
# It is never shipped.
#
# Host tools: python3, make, sh. Linux or macOS (on Windows, use WSL).
#
# Standard library only, sharing config/engine.py's helpers.
# =============================================================================

import argparse
import hashlib
import json
import os
import shlex
import shutil
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from engine import (Host, die, info, has, run_ok, ncpu, read_version,  # noqa: E402
                    download, extract, single_dir, SDL, LOCAL, ROOT, DIST)

HERE = os.path.dirname(os.path.abspath(__file__))

ZIG_VERSION = "0.14.1"
# ArkOS has glibc 2.30. 2.27 also covers the older PortMaster firmwares.
GLIBC_TARGET = "2.27"
TARGET = "aarch64-linux-gnu." + GLIBC_TARGET

# (host family, host arch) -> platform part of the official ziglang wheel name
ZIG_WHEELS = {
    ("linux", "x64"): "manylinux_2_12_x86_64",
    ("linux", "arm64"): "manylinux_2_17_aarch64",
    ("darwin", "x64"): "macosx_12_0_x86_64",
    ("darwin", "arm64"): "macosx_12_0_arm64",
}

# Only the exported symbols of this SDL2 matter, so every backend is off.
SDL2_OFF = ("static", "video-x11", "video-wayland", "video-kmsdrm",
            "video-vulkan", "video-opengl", "video-opengles", "alsa",
            "pulseaudio", "pipewire", "jack", "sndio", "oss", "dbus", "ibus",
            "libudev", "hidapi")


def ensure_zig(host):
    """Path of a zig executable: $ZIG, or the pinned one fetched into local/."""
    if os.environ.get("ZIG"):
        return os.path.abspath(os.environ["ZIG"])

    root = os.path.join(LOCAL, "zig-" + ZIG_VERSION)
    zig = os.path.join(root, "ziglang", "zig")
    if os.path.exists(zig):
        return zig

    tag = ZIG_WHEELS.get((host.family, host.arch))
    if not tag:
        die("no pinned zig for %s/%s: install zig %s and set ZIG=/path/to/zig"
            % (host.family, host.arch, ZIG_VERSION))

    index = os.path.join(LOCAL, "deps", "ziglang-%s.json" % ZIG_VERSION)
    download("https://pypi.org/pypi/ziglang/%s/json" % ZIG_VERSION, index)
    with open(index) as f:
        wheels = [u for u in json.load(f)["urls"] if tag in u["filename"]]
    if not wheels:
        die("PyPI has no ziglang %s wheel for %s" % (ZIG_VERSION, tag))

    wheel = os.path.join(LOCAL, "deps", wheels[0]["filename"])
    download(wheels[0]["url"], wheel)
    digest = hashlib.sha256()
    with open(wheel, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    if digest.hexdigest() != wheels[0]["digests"]["sha256"]:
        os.remove(wheel)
        die("SHA-256 mismatch on " + wheels[0]["filename"])

    info("extract zig " + ZIG_VERSION)
    with zipfile.ZipFile(wheel) as z:
        z.extractall(root)
    os.chmod(zig, 0o755)  # zipfile does not restore the executable bit
    return zig


def write_tool(name, command):
    """A one-word wrapper, which configure and libtool handle better than
    `zig cc -target ...`."""
    path = os.path.join(LOCAL, "r36s-bin", name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write('#!/bin/sh\nexec %s "$@"\n'
                % " ".join(shlex.quote(c) for c in command))
    os.chmod(path, 0o755)
    return path


def build_sdl2(tools):
    """Link-only SDL2 for the target. Idempotent."""
    spec = SDL[2]
    prefix = os.path.join(LOCAL, "r36s-%s" % spec["tag"])
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("SDL2 ready (local, r36s)")
        return prefix

    ball = os.path.join(LOCAL, "deps", os.path.basename(spec["url"]))
    download(spec["url"], ball)
    src_root = os.path.join(LOCAL, "r36s-sdl-src")
    shutil.rmtree(src_root, ignore_errors=True)
    os.makedirs(src_root)
    extract(ball, src_root)
    src = single_dir(src_root)
    build = os.path.join(src, "build-r36s")
    os.makedirs(build)

    cfg = ["/bin/sh", os.path.join(src, "configure"),
           "--host=aarch64-linux-gnu", "--prefix=" + prefix]
    cfg += ["--disable-" + feature for feature in SDL2_OFF]
    cfg += ["CC=" + tools["cc"], "AR=" + tools["ar"],
            "RANLIB=" + tools["ranlib"]]

    info("building a link-only SDL2 for %s ..." % TARGET)
    if not run_ok(cfg, cwd=build):
        die("SDL2 configure failed")
    if not run_ok(["make", "-j%d" % ncpu()], cwd=build):
        die("SDL2 build failed")
    if not run_ok(["make", "install"], cwd=build):
        die("SDL2 install failed")

    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def main(argv):
    ap = argparse.ArgumentParser(description="minicraft R36S (PortMaster) build")
    ap.add_argument("--no-zip", action="store_true",
                    help="only stage the port under dist/r36s/package")
    ap.add_argument("--keep-local", action="store_true",
                    help="do not delete local/ when done")
    args = ap.parse_args(argv)

    host = Host.detect()
    if host.family not in ("linux", "darwin"):
        die("the R36S port builds on Linux or macOS (on Windows, use WSL)")
    if not has("make"):
        die("make is required")

    # zig keeps its caches in $HOME by default; keep them with everything else.
    os.environ["ZIG_GLOBAL_CACHE_DIR"] = os.path.join(LOCAL, "zig-cache")
    os.environ["ZIG_LOCAL_CACHE_DIR"] = os.path.join(LOCAL, "zig-cache")

    zig = ensure_zig(host)
    # zig cc turns -Wdate-time on by itself (reproducible builds), and -Werror
    # would then stop on the crash handler's build stamp. Its UB sanitizer is
    # switched off too, so the game behaves as it does when built with GCC.
    tools = {
        "cc": write_tool("r36s-cc", [zig, "cc", "-target", TARGET,
                                     "-Wno-date-time",
                                     "-fno-sanitize=undefined"]),
        "ar": write_tool("r36s-ar", [zig, "ar"]),
        "ranlib": write_tool("r36s-ranlib", [zig, "ranlib"]),
    }
    sdl2 = build_sdl2(tools)

    env_mk = os.path.join(LOCAL, "env-r36s.mk")
    with open(env_mk, "w") as f:
        f.write("# Generated by config/r36s/build.py\n")
        f.write("R36S_CC := %s\n" % tools["cc"])
        f.write("R36S_SDL2 := %s\n" % sdl2)
        f.write("R36S_GLIBC := %s\n" % GLIBC_TARGET)
        f.write("NOZIP := %s\n" % ("1" if args.no_zip else ""))

    if not run_ok(["make", "-C", HERE, "PYTHON=" + sys.executable]):
        die("R36S build failed")

    if args.keep_local:
        info("keeping local/ (use --keep-local next time to reuse it)")
    else:
        info("cleaning local/ ...")
        shutil.rmtree(LOCAL, ignore_errors=True)

    info("done. %s" % (os.path.join(DIST, "r36s", "package") if args.no_zip else
                       os.path.join(DIST, "minicraft_%s_r36s-arm64.zip"
                                    % read_version())))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
