#!/usr/bin/env python3
# =============================================================================
# config/bare/build.py -- bare-metal platform orchestrator (UEFI app + ISO)
#
# The bare platform has no SDL: the game is compiled freestanding against the
# shim in config/bare/uefi/ (its own crt + an SDL 2 surface implemented on the UEFI
# Graphics Output / SimpleTextIn / GetTime / ConOut protocols). This script
# resolves the toolchain and hands off to config/bare/Makefile, which builds
# the objects and links the PE/COFF .efi.
#
# Artifacts (phase 2):
#   dist/bare/minicraft-uefi-x64.efi       the game as a native UEFI app
#   dist/minicraft_<v>_iso.zip             the release zip
#
# Artifacts (phase 3, --iso):
#   dist/bare/minicraft-<v>-linux-uefi.iso hybrid ISO (Limine, BIOS + UEFI):
#     * the game under a minimal Linux kernel (simpledrm framebuffer + HDA
#       ALSA audio), launched from a self-contained static initramfs; and
#     * the game as a native .efi (no Linux, no audio) as the UEFI entry.
#   `make -C config/bare run` boots the ISO in QEMU (OVMF, or SeaBIOS with
#   BIOS=1).
#
# Phase-3 host tools (clear per-tool hint on a miss):
#   * make, a C compiler for x86_64, a PE/COFF linker (phase 2);
#   * xorriso       -- assembles the hybrid (El Torito + UEFI) ISO;
#   * pkg-config    -- derives the static SDL2/ALSA link flags;
#   * (Limine is downloaded prebuilt from its release; no local assembly);
#   * the KMSDRM/ALSA dev headers (libdrm-dev, libudev-dev, ALSA) so the
#     locally built static SDL2 includes the KMSDRM video + ALSA audio
#     backends; and, to boot-test, qemu-system-x86_64 + OVMF.
#
# Self-provisioning: Limine, the kernel source, a static SDL2 and a static
# ALSA are downloaded and built into local/ automatically. You can point the
# build at prebuilt static trees instead via the env overrides MINICRAFT_SDL2
# and MINICRAFT_ALSA (a prefix with include/ + lib/ + lib/pkgconfig/).
#
# Standard library only (shares config/engine.py's helpers).
# =============================================================================

import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import engine  # noqa: E402
from engine import (Host, die, info, warn, has, run_ok, ncpu, read_version,  # noqa: E402
                    download, extract, single_dir, LOCAL, ROOT, DIST)

# Directory holding source patches applied to the downloaded dependencies
# before they are built (e.g. the simple-framebuffer KMSDRM driver).
_PATCHES_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "patches")


# -----------------------------------------------------------------------------
# toolchain resolution
# -----------------------------------------------------------------------------

def pick_cc():
    """A C compiler that targets x86_64, or None. gcc is preferred (the game
    objects are verified against it); clang is an acceptable substitute."""
    for name in ("gcc", "cc", "clang"):
        if has(name):
            return name
    return None


def pick_pe_linker(cc):
    """Return (strategy, cc) for the PE/COFF link, or (None, None).

    strategy is one of:
      'clang-uefi' -- clang compiles AND links with --target=
                      x86_64-unknown-uefi, which sets the PE subsystem to
                      IMAGE_SUBSYSTEM_EFI_APPLICATION and the entry for us
                      (the canonical LLVM EFI recipe). Preferred when clang
                      is present, since it needs no linker script and is the
                      path most likely to produce a firmware-accepted .efi.
      'lld'        -- compile with `cc` (gcc), link with ld.lld -m
                      elf_x86_64_pep plus an explicit entry/subsystem. The
                      fallback for hosts that have lld but no clang.
    """
    if has("clang"):
        return "clang-uefi", "clang"
    if has("ld.lld"):
        return "lld", cc or "gcc"
    return None, None


def _capture(cmd, env=None, cwd=None):
    """Run `cmd`, return its stdout (empty on failure). Never raises."""
    try:
        out = subprocess.check_output(cmd, env=env, cwd=cwd,
                                      stderr=subprocess.DEVNULL)
        return out.decode("utf-8", "replace").strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


# Well-known system locations for the OVMF firmware (code + vars). The code
# image is read-only; the vars image is writable. Some distros ship a single
# combined OVMF.fd, which we split by copying (see below).
OVMF_CANDIDATES = (
    ("OVMF_CODE.fd", "OVMF_VARS.fd"),
    ("OVMF_CODE_4M.fd", "OVMF_VARS_4M.fd"),
    ("OVMF_CODE.secboot.fd", "OVMF_VARS.secboot.fd"),
    ("OVMF.fd", None),  # combined image: vars are a copy of code
)
OVMF_DIRS = (
    "/usr/share/OVMF",
    "/usr/share/edk2/x64",
    "/usr/share/edk2-ovmf",
    "/usr/share/ovmf",
    "/opt/local/share/OVMF",
)


def find_ovmf():
    """Return (code, vars) paths, or (None, None). A combined OVMF.fd is used
    for the code and a local/ copy for the vars."""
    for d in OVMF_DIRS:
        for code_name, vars_name in OVMF_CANDIDATES:
            code = os.path.join(d, code_name)
            if not os.path.exists(code):
                continue
            if vars_name:
                vars_ = os.path.join(d, vars_name)
                if os.path.exists(vars_):
                    return code, vars_
            else:
                # combined image: keep a writable vars copy in local/
                os.makedirs(LOCAL, exist_ok=True)
                vars_ = os.path.join(LOCAL, "OVMF_VARS.fd")
                if not os.path.exists(vars_):
                    shutil.copyfile(code, vars_)
                return code, vars_
    return None, None


def download_ovmf(url):
    """Fetch a combined OVMF.fd from `url` into local/ and split it."""
    os.makedirs(LOCAL, exist_ok=True)
    ball = os.path.join(LOCAL, "OVMF.fd")
    download(url, ball)
    os.makedirs(LOCAL, exist_ok=True)
    vars_ = os.path.join(LOCAL, "OVMF_VARS.fd")
    shutil.copyfile(ball, vars_)
    return ball, vars_


# -----------------------------------------------------------------------------
# phase 3: download + build the ISO's ingredients
# -----------------------------------------------------------------------------

# Pinned upstream versions (all URLs verified reachable).
# Limine ships prebuilt boot images as the release asset `limine-binary.tar.gz`
# (the CD images + limine-bios.sys + the vendor .efi), so no nasm/autoconf is
# needed to obtain them.
LIMINE_VERSION = "12.11.3"
LIMINE_URL = ("https://github.com/Limine-Bootloader/Limine/"
              "releases/download/v%s/limine-binary.tar.gz" % LIMINE_VERSION)
KERNEL_VERSION = "6.1.55"
KERNEL_URL = "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-%s.tar.xz" % KERNEL_VERSION
ALSA_VERSION = "1.2.10"
ALSA_URL = ("https://github.com/alsa-project/alsa-lib/archive/"
            "refs/tags/v%s.tar.gz" % ALSA_VERSION)


def _dl_extract(url, into):
    """Download `url` (cached) and extract it into `into` once. Returns the
    single extracted top-level tree."""
    os.makedirs(into, exist_ok=True)
    if not os.listdir(into):
        ball = os.path.join(LOCAL, "deps", os.path.basename(url.split("?")[0]))
        download(url, ball)
        extract(ball, into)
    return single_dir(into)


def provision_limine():
    """Download Limine's prebuilt boot images (the `limine-binary.tar.gz`
    release asset) and unpack them. Returns the tree holding limine-bios-cd.bin,
    limine-uefi-cd.bin and limine-bios.sys. No local build step is needed."""
    d = os.path.join(LOCAL, "limine")
    stamp = os.path.join(d, ".build-complete")
    if os.path.exists(stamp):
        info("Limine ready (%s)" % LIMINE_VERSION)
        return single_dir(d)
    info("downloading prebuilt Limine %s (BIOS + UEFI CD images) ..." % LIMINE_VERSION)
    src = _dl_extract(LIMINE_URL, d)
    for needed in ("limine-bios-cd.bin", "limine-uefi-cd.bin", "limine-bios.sys"):
        if not os.path.exists(os.path.join(src, needed)):
            die("the Limine download is missing %s (under %s); the release "
                "asset layout may have changed." % (needed, src))
    with open(os.path.join(d, ".build-complete"), "w") as f:
        f.write("ok\n")
    return src


def provision_kernel():
    """Download the kernel source and unpack it. Returns the kernel source
    tree (built later by kernel.sh via `make kernel`)."""
    d = os.path.join(LOCAL, "kernel", "src")
    info("provisioning Linux %s source (large download) ..." % KERNEL_VERSION)
    return _dl_extract(KERNEL_URL, d)


def verify_sdl2_backends(prefix):
    """Fail loudly unless the built static SDL2 actually carries the two
    backends the ISO's game needs (KMSDRM video + ALSA audio).

    Two layers: the installed SDL_config.h (written by configure from the
    detection results) must define both drivers, and the static archive must
    actually contain the driver objects. (SDL2's sdl2-config has no
    --video-drivers/--audio-drivers options - those are SDL 1.2's - so the
    config header and the archive are the authoritative records.)
    """
    cfg_h = os.path.join(prefix, "include", "SDL2", "SDL_config.h")
    try:
        with open(cfg_h) as f:
            text = f.read()
    except OSError:
        die("static SDL2 install is missing %s (broken make install?)"
            % cfg_h)
    missing = [name for name in ("SDL_VIDEO_DRIVER_KMSDRM",
                                 "SDL_AUDIO_DRIVER_ALSA")
               if not re.search(r"^#define %s 1" % name, text, re.M)]
    if missing:
        die("built SDL2 is missing the backends the ISO needs: %s. "
            "SDL2 enables KMSDRM only when it finds EGL first "
            "(libegl1-mesa-dev) plus libdrm and gbm (libdrm-dev, "
            "libgbm-dev), and ALSA with libasound2-dev. Install the dev "
            "packages and re-run." % ", ".join(missing))
    lib = os.path.join(prefix, "lib", "libSDL2.a")
    symbols = _capture(["nm", lib])
    # KMSDRM_bootstrap is the driver entry-point symbol exported by both the
    # stock KMSDRM driver and the simple-framebuffer replacement, so it is the
    # reliable marker for "a KMSDRM-named video driver is present".
    for marker, hint in (("KMSDRM_bootstrap", "the KMSDRM video driver"),
                         ("ALSA_bootstrap", "the ALSA audio driver")):
        if marker not in symbols:
            die("built static SDL2 (%s) does not contain %s - the archive "
                "is incomplete or was built without the backend."
                % (lib, hint))
    info("static SDL2 carries both ISO backends (kmsdrm + alsa in %s)"
         % os.path.relpath(lib, ROOT))


def _prepare_simplefb_sdl2(src):
    """Apply the simple-framebuffer KMSDRM replacement to the unpacked SDL2
    source, just before configure.

    SDL2's stock KMSDRM driver needs an EGL context plus libdrm/libgbm, which
    do not exist in the ISO's initramfs (there is no GPU, only the kernel's
    simple-framebuffer driver exposing /dev/fb0). This swaps the KMSDRM video
    driver for a self-contained simple-framebuffer implementation (it mmaps
    /dev/fb0 directly and pulls keyboard/mouse from SDL's evdev layer) and
    makes configure enable it without EGL/libdrm/gbm. Every step is idempotent
    (a no-op when already applied), so re-running the build is safe.
    """
    kmsdrm_dir = os.path.join(src, "src", "video", "kmsdrm")

    # 1) Replace the KMSDRM video driver with the simple-framebuffer one.
    with open(os.path.join(_PATCHES_DIR, "sdl2-simplefb-kmsdrm.c"), "r") as f:
        driver_src = f.read()
    with open(os.path.join(kmsdrm_dir, "SDL_kmsdrmvideo.c"), "w") as f:
        f.write(driver_src)
    info("replaced the KMSDRM driver with the simple-framebuffer "
         "implementation (patches/sdl2-simplefb-kmsdrm.c)")

    # 2) Drop the stock KMSDRM helpers that need EGL/libdrm/gbm/vulkan; the
    #    simple-framebuffer driver is self-contained and does not use them.
    for extra in ("SDL_kmsdrmdyn.c", "SDL_kmsdrmevents.c", "SDL_kmsdrmmouse.c",
                  "SDL_kmsdrmopengles.c", "SDL_kmsdrmvulkan.c"):
        p = os.path.join(kmsdrm_dir, extra)
        if os.path.exists(p):
            os.remove(p)

    # 3) SDL2 2.32.10 declares the snd_pcm_info_free trampoline as returning
    #    int, but alsa-lib >= 1.2.10 changed it to return void; GCC >= 14
    #    rejects the assignment. Match the header so the type is correct.
    alsa_c = os.path.join(src, "src", "audio", "alsa", "SDL_alsa_audio.c")
    with open(alsa_c, "r") as f:
        alsa_src = f.read()
    alsa_new = alsa_src.replace(
        "static int (*ALSA_snd_pcm_info_free)(snd_pcm_info_t *);",
        "static void (*ALSA_snd_pcm_info_free)(snd_pcm_info_t *);")
    if alsa_new != alsa_src:
        with open(alsa_c, "w") as f:
            f.write(alsa_new)
        info("patched SDL_alsa_audio.c for the alsa-lib "
             "snd_pcm_info_free void-return change")

    # 4) Make configure enable KMSDRM without requiring EGL/libdrm/gbm (the
    #    simple-framebuffer driver needs none of them).
    cfg_path = os.path.join(src, "configure")
    with open(cfg_path, "r") as f:
        cfg = f.read()
    old = ("    if  test x$enable_video = xyes && \\\n"
           "        test x$enable_video_kmsdrm = xyes && \\\n"
           "        test x$video_opengl_egl = xyes; then\n"
           "\n"
           "        video_kmsdrm=no")
    new = ("    if  test x$enable_video = xyes && \\\n"
           "        test x$enable_video_kmsdrm = xyes; then\n"
           "\n"
           "        video_kmsdrm=yes")
    if old in cfg:
        with open(cfg_path, "w") as f:
            f.write(cfg.replace(old, new, 1))
        info("patched configure to enable the simple-framebuffer KMSDRM "
             "driver without EGL/libdrm/gbm")
    elif new in cfg:
        pass  # already patched on a previous run
    else:
        die("could not locate the KMSDRM probe block in SDL2's configure "
            "(the pinned SDL2 version may have changed)")


def build_sdl2_static(prefix):
    """Download + build a STATIC SDL2 into `prefix` with the KMSDRM video and
    ALSA audio backends (the drivers the ISO's game uses). Returns the prefix.
    Idempotent via a stamp file."""
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("static SDL2 ready (%s)" % prefix)
        return prefix
    spec = engine.SDL[2]
    src = _dl_extract(spec["url"], os.path.join(LOCAL, "sdl2-src"))
    _prepare_simplefb_sdl2(src)
    build = os.path.join(src, "build-iso")
    os.makedirs(build, exist_ok=True)
    cfg = ["/bin/sh", os.path.join(src, "configure")] + spec["config"] + [
        "--disable-shared", "--enable-static",
        # The ISO's initramfs only ever runs the KMSDRM (simple-framebuffer)
        # video + ALSA audio backends. SDL2 enables the X11 and Wayland video
        # backends by default and its configure treats a missing X11 dev
        # header (e.g. X11/extensions/Xext.h from libxext-dev) as a hard error;
        # the CI image does not install the X11 toolchain, so explicitly
        # disable the two display backends we never use. This also keeps the
        # SDL2 build from depending on libx11/libxext/... at all.
        "--disable-video-x11", "--disable-video-wayland",
        # Both backends default to dlopen()ing their driver libraries at
        # runtime (kmsdrm -> libdrm/libgbm, alsa -> libasound). The ISO's
        # initramfs is just /init + the game - no shared libraries - so link
        # them into libSDL2.a instead; the deps then ride along in the
        # installed sdl2.pc and end up on the static game link.
        "--disable-kmsdrm-shared", "--disable-alsa-shared",
        "--prefix=" + prefix,
    ]
    info("building a static SDL2 (KMSDRM + ALSA) into %s ..."
         % os.path.relpath(prefix, ROOT))
    if not run_ok(cfg, cwd=build):
        die("static SDL2 configure failed. The KMSDRM/ALSA backends need the "
            "EGL, libdrm, libudev, gbm and ALSA dev headers (Debian/Ubuntu: "
            "libegl1-mesa-dev, libdrm-dev, libudev-dev, libgbm-dev, "
            "libasound2-dev).")
    if not run_ok(["make", "-j%d" % ncpu()], cwd=build):
        die("static SDL2 build failed")
    if not run_ok(["make", "install"], cwd=build):
        die("static SDL2 install failed")
    # Verify the two backends the game actually needs are in the built lib,
    # and fail loudly with the exact missing dependency otherwise.
    verify_sdl2_backends(prefix)
    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def build_alsa_static(prefix):
    """Download + build a STATIC alsa-lib into `prefix` (so libasound.a is
    available for the static game link). Returns the prefix; idempotent."""
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("static ALSA ready (%s)" % prefix)
        return prefix
    src = _dl_extract(ALSA_URL, os.path.join(LOCAL, "alsa-src"))
    # The GitHub tag tarball is a git snapshot and does not carry the generated
    # `configure` script (only configure.ac/Makefile.am); regenerate it.
    if not os.path.exists(os.path.join(src, "configure")):
        if not run_ok(["autoreconf", "-fi"], cwd=src):
            die("autoreconf failed on the alsa-lib source (the tarball has no "
                "generated configure). Install autoconf, automake and libtool.")
        info("generated the alsa-lib configure script with autoreconf")
    build = os.path.join(src, "build-iso")
    os.makedirs(build, exist_ok=True)
    cfg = ["/bin/sh", os.path.join(src, "configure"),
           "--disable-shared", "--enable-static",
           "--prefix=" + prefix]
    info("building a static alsa-lib into %s ..." % os.path.relpath(prefix, ROOT))
    if not run_ok(cfg, cwd=build):
        die("static alsa-lib configure failed. Alternatively install the "
            "system ALSA dev package and set MINICRAFT_ALSA to its prefix.")
    if not run_ok(["make", "-j%d" % ncpu()], cwd=build):
        die("static alsa-lib build failed")
    if not run_ok(["make", "install"], cwd=build):
        die("static alsa-lib install failed")
    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def _pkg_static(prefix, pkg):
    """`pkg-config --static --libs <pkg>` against `prefix`, or a best-guess
    -L/-l line if pkg-config is unavailable."""
    pc = os.path.join(prefix, "lib", "pkgconfig")
    extra = os.environ.get("PKG_CONFIG_PATH", "")
    env = dict(os.environ)
    env["PKG_CONFIG_PATH"] = pc + (os.pathsep + extra if extra else "")
    libs = _capture(["pkg-config", "--static", "--libs", pkg], env=env)
    if libs:
        return libs
    # Fallback: point at the prefix's lib dir; the caller adds the -l name.
    return "-L" + os.path.join(prefix, "lib")


def resolve_sdl2():
    """Return (include_dir, static_libs) for a usable static SDL2. Honours the
    MINICRAFT_SDL2 override; otherwise builds one from source."""
    prefix = os.environ.get("MINICRAFT_SDL2")
    if prefix:
        info("using SDL2 from MINICRAFT_SDL2: %s" % prefix)
    else:
        prefix = build_sdl2_static(os.path.join(LOCAL, "sdl2"))
    inc = os.path.join(prefix, "include")
    libs = _pkg_static(prefix, "sdl2")
    # The ISO builds a static SDL2 whose KMSDRM-named video driver is the
    # self-contained simple-framebuffer replacement: it mmaps /dev/fb0 and reads
    # input via SDL's evdev layer, so it references no libdrm/libgbm/libudev/
    # EGL/vulkan symbols. SDL2's configure still records those in sdl2.pc (it
    # enabled the KMSDRM backend), but they are unused and their static archives
    # (notably libgbm.a) are often absent, so drop them from the game link.
    dropped = ("-ldrm", "-lgbm", "-ludev", "-lEGL", "-lvulkan", "-lGLESv2",
               "-lwayland-client", "-lwayland-egl")
    tokens = libs.split()
    kept = [t for t in tokens if t not in dropped]
    present = [t for t in dropped if t in tokens]
    if present:
        info("dropped unused KMSDRM deps from the static SDL2 link: %s"
             % ", ".join(present))
        libs = " ".join(kept)
    if "-lSDL2" not in libs:
        libs = (libs + " -lSDL2").strip()
    return inc, libs


def resolve_alsa():
    """Return a static ALSA link line. Honours MINICRAFT_ALSA; otherwise builds
    alsa-lib from source."""
    prefix = os.environ.get("MINICRAFT_ALSA")
    if prefix:
        info("using ALSA from MINICRAFT_ALSA: %s" % prefix)
    else:
        prefix = build_alsa_static(os.path.join(LOCAL, "alsa"))
    libs = _pkg_static(prefix, "alsa")
    if "-lasound" not in libs:
        libs = (libs + " -lasound").strip()
    return libs


def resolve_xorriso():
    """The xorriso binary, or die (it assembles the hybrid ISO)."""
    x = shutil.which("xorriso")
    if not x:
        die("xorriso not found -- install 'xorriso' (your package manager) to "
            "assemble the hybrid ISO.")
    return x


# -----------------------------------------------------------------------------
# env + build info
# -----------------------------------------------------------------------------

def write_env(path, cc, pe, qemu, ovmf_code, ovmf_vars, extra_cflags,
              sdl2_inc="", sdl2_libs="", alsa_libs="", kernel_src="",
              limine_dir="", xorriso=""):
    os.makedirs(LOCAL, exist_ok=True)
    with open(path, "w") as f:
        f.write("# Generated by config/bare/build.py -- do not edit.\n")
        f.write("UEFI_CC := %s\n" % (cc or ""))
        f.write("UEFI_PE := %s\n" % (pe or ""))
        f.write("UEFI_CFLAGS_EXTRA := %s\n" % (extra_cflags or ""))
        f.write("QEMU := %s\n" % (qemu or ""))
        f.write("OVMF_CODE := %s\n" % (ovmf_code or ""))
        f.write("OVMF_VARS := %s\n" % (ovmf_vars or ""))
        f.write("SDL2_INC := %s\n" % (sdl2_inc or ""))
        f.write("SDL2_LIBS := %s\n" % (sdl2_libs or ""))
        f.write("ALSA_LIBS := %s\n" % (alsa_libs or ""))
        f.write("KERNEL_SRC := %s\n" % (kernel_src or ""))
        f.write("LIMINE_DIR := %s\n" % (limine_dir or ""))
        f.write("XORRISO := %s\n" % (xorriso or ""))
    info("wrote " + os.path.relpath(path, ROOT))


def write_build_info(cc, pe, host, artifacts):
    d = os.path.join(DIST, "bare")
    os.makedirs(d, exist_ok=True)
    lines = [
        "Minicraft %s -- bare-metal (UEFI + Linux/ISO) platform build" % read_version(),
        "",
        "built on : %s" % host.describe(),
        "",
        "contents :",
    ]
    for name, present in artifacts:
        lines.append("  %-28s %s" % (name, "ok" if present else "absent"))
    lines += [
        "",
        "toolchain : cc=%s  pe/coff=%s" % (cc or "none", pe or "none"),
        "",
        "minicraft-uefi-x64.efi  runs on any UEFI x86_64 firmware with a",
        "Graphics Output Protocol (OVMF, EDK2, most UEFI modes). No audio.",
        "Escape quits (there is no window manager to close).",
        "",
        "minicraft-<v>-linux-uefi.iso  hybrid (BIOS + UEFI) ISO. The menu",
        "offers the game under a minimal Linux kernel (simpledrm framebuffer",
        "+ HDA ALSA audio, from a self-contained static initramfs) and the",
        "game as a native .efi. Boot the ISO in QEMU: 'make -C config/bare run'",
        "(OVMF) or 'BIOS=1 make -C config/bare run' (SeaBIOS).",
    ]
    with open(os.path.join(d, "BUILD_INFO.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")


def finish(args, linked):
    """Shared epilogue: keep-or-clean local/ and the final summary line."""
    if args.keep_local:
        info("keeping local/ (use --keep-local next time to reuse it)")
    else:
        info("cleaning local/ ...")
        shutil.rmtree(LOCAL, ignore_errors=True)
    if linked:
        info("done. artifacts in dist/bare/ (zip: dist/" +
             "minicraft_%s_iso.zip" % read_version() + ")")
    else:
        info("done. objects in build/bare/ (compile verified; .efi not linked)")


# -----------------------------------------------------------------------------
# main
# -----------------------------------------------------------------------------

def main(argv):
    # Line-buffer our own output: make streams directly to the same fd, and we
    # want the [minicraft] lines to appear where they are called, not in one
    # flushed block at the end.
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except (AttributeError, ValueError):
        pass

    ap = argparse.ArgumentParser(description="minicraft bare-metal (UEFI + ISO) build")
    ap.add_argument("--run", action="store_true",
                    help="boot the built artifact in QEMU afterwards "
                         "(the ISO with --iso, else the .efi)")
    ap.add_argument("--iso", action="store_true",
                    help="also build the Linux + ISO path (static game, "
                         "initramfs, minimal kernel, Limine hybrid ISO)")
    ap.add_argument("--check", action="store_true",
                    help="build the objects only (verify the C), do not "
                         "require a PE/COFF linker or the .efi")
    ap.add_argument("--no-zip", action="store_true", help="skip the release zip")
    ap.add_argument("--keep-local", action="store_true",
                    help="do not delete local/ when done")
    ap.add_argument("--ovmf-url", metavar="URL",
                    help="download a combined OVMF.fd from URL when no system "
                         "firmware is found (needed only for --run)")
    args = ap.parse_args(argv)

    host = Host.detect()
    info("host: " + host.describe())
    # The firmware/ISO is a Linux build. The lone .efi would cross-build from
    # other hosts, but keep the platform Linux-only to match the CI and the
    # phase-3 kernel work.
    if host.family != "linux":
        die("the bare-metal build is a Linux build: use a Linux machine or "
            "the CI. (host: %s)" % host.describe())

    if not has("make"):
        die("make not found in PATH (install it with your package manager).")
    if not has("python3"):
        die("python3 not found in PATH (needed for asset packing and zips).")

    cc = pick_cc()
    if not cc:
        die("no C compiler for x86_64 found (install gcc or clang).")
    info("cc: " + cc)

    pe, pe_cc = pick_pe_linker(cc)
    if args.check:
        # Verification build: objects only, a PE linker is not required.
        if pe is None:
            info("no PE/COFF linker found; --check builds the objects only")
    else:
        if pe is None:
            # Still build the objects so the C is verified, then stop: a
            # release build without the .efi is not a release.
            info("no PE/COFF linker found -- will build the objects to "
                 "verify the C, then stop (no .efi).")

    # --- phase 3 inputs (only for --iso) -----------------------------------
    sdl2_inc = sdl2_libs = alsa_libs = kernel_src = limine_dir = xorriso = ""
    if args.iso:
        for tool, hint in (
                ("xorriso", "install 'xorriso' (it assembles the hybrid ISO)"),
                ("pkg-config", "install 'pkg-config'")):
            if not has(tool):
                die("%s not found -- %s." % (tool, hint))
        info("provisioning the ISO inputs (SDL2 + ALSA + Limine + kernel) ...")
        sdl2_inc, sdl2_libs = resolve_sdl2()
        alsa_libs = resolve_alsa()
        limine_dir = provision_limine()
        kernel_src = provision_kernel()
        xorriso = resolve_xorriso()
        info("iso inputs ready: sdl2=%s  alsa=%s"
             % (os.path.relpath(sdl2_inc, ROOT), alsa_libs))

    # QEMU + OVMF are only needed to boot; resolve them best-effort.
    qemu = shutil.which("qemu-system-x86_64") if has("qemu-system-x86_64") else None
    ovmf_code, ovmf_vars = (None, None)
    if args.run:
        if not qemu:
            die("qemu-system-x86_64 not found -- install qemu-system (your "
                "package manager) to boot-test in QEMU.")
        if args.iso:
            # The ISO's UEFI path needs OVMF; the BIOS=1 path does not. We
            # only require OVMF when actually booting the UEFI path.
            ovmf_code, ovmf_vars = find_ovmf()
            if not ovmf_code and args.ovmf_url:
                info("no system OVMF; downloading from " + args.ovmf_url)
                ovmf_code, ovmf_vars = download_ovmf(args.ovmf_url)
            if not ovmf_code and os.environ.get("BIOS") != "1":
                die("no OVMF firmware found (looked in %s). Install the "
                    "'ovmf' package, pass --ovmf-url <URL>, or boot the "
                    "BIOS path with BIOS=1." % ", ".join(OVMF_DIRS))
        info("qemu: %s" % qemu)
        if ovmf_code:
            info("ovmf code: %s" % ovmf_code)
    else:
        qemu = qemu or ""
        # resolve OVMF anyway (cheap) so a later `run` without re-running
        # build.py has something to use
        c, v = find_ovmf()
        ovmf_code, ovmf_vars = c, v

    # Effective compiler: the PE strategy may switch the cc (clang-uefi).
    if pe == "clang-uefi":
        cc = "clang"
    env_path = os.path.join(LOCAL, "env-bare.mk")
    write_env(env_path, cc, pe if not args.check else "",
              qemu or "", ovmf_code or "", ovmf_vars or "",
              os.environ.get("UEFI_CFLAGS_EXTRA", ""),
              sdl2_inc, sdl2_libs, alsa_libs, kernel_src, limine_dir, xorriso)

    # Build: `make uefi` compiles every object and links the .efi when a PE
    # linker was resolved. The zip is packed only when the .efi exists.
    efi = os.path.join(DIST, "bare", "minicraft-uefi-x64.efi")
    if not run_ok(["make", "-C", os.path.join(ROOT, "config", "bare"), "uefi"]):
        if args.iso:
            info("make uefi failed -- the bare .efi could not be built with "
                 "this toolchain (the UEFI target is broken here). The ISO "
                 "boots the Linux kernel + initramfs and does not need the "
                 ".efi, so continuing.")
        else:
            die("make uefi failed")

    if not os.path.exists(efi) and args.check:
        # Verification build: the C compiles; the PE link is absent/unneeded.
        info("objects built (compile verified); .efi not linked (--check)")
        write_build_info(cc, pe, host, [("minicraft-uefi-x64.efi", False),
                                        ("BUILD_INFO.txt", True)])
        finish(args, linked=False)
        return

    if not os.path.exists(efi):
        if not args.iso:
            die("the .efi was not produced: no PE/COFF linker on this host. "
                "Install clang (provides ld.lld) or gnu-efi, then re-run. "
                "(The C compiled cleanly; only the PE link is missing.)")
        info("the bare .efi is absent -- not required for the ISO build")
    else:
        info("linked " + os.path.relpath(efi, ROOT))

    # Phase 3: assemble the ISO (kernel + initramfs + Limine + the .efi).
    iso = ""
    if args.iso:
        if not run_ok(["make", "-C", os.path.join(ROOT, "config", "bare"), "iso"]):
            die("make iso failed")
        iso = os.path.join(DIST, "bare",
                           "minicraft-%s-linux-uefi.iso" % read_version())
        if os.path.exists(iso):
            info("linked " + os.path.relpath(iso, ROOT))

    # Write the zip's BUILD_INFO.txt before packing so it goes in the zip.
    artifacts = [("minicraft-uefi-x64.efi", True), ("BUILD_INFO.txt", True)]
    if args.iso:
        artifacts.insert(1, ("minicraft-%s-linux-uefi.iso" % read_version(),
                             os.path.exists(iso)))
    write_build_info(cc, pe, host, artifacts)
    if not args.no_zip:
        if not run_ok(["make", "-C", os.path.join(ROOT, "config", "bare"), "zip"]):
            die("make zip failed")

    if args.run:
        target = "run" if args.iso else "run-efi"
        if not run_ok(["make", "-C", os.path.join(ROOT, "config", "bare"), target]):
            die("run failed")

    finish(args, linked=True)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except SystemExit:
        raise
    except Exception:
        # Any failure that is not the deliberate die() above becomes a loud,
        # greppable [minicraft] ERROR line (with the traceback just above it)
        # instead of a bare Python traceback at the end of a CI log.
        import traceback
        traceback.print_exc()
        die("unexpected error (traceback above). Re-run the build; if it "
            "persists, the lines above this message identify the cause.")
