#!/usr/bin/env python3
# =============================================================================
# config/bare/build.py -- bootable multi-arch Linux ISO orchestrator
#
# Builds a single hybrid Limine ISO (BIOS + UEFI x64 + UEFI IA-32, CD + USB)
# that boots Minicraft directly as /init under a minimal Linux kernel on both
# 32-bit (i686) and 64-bit (x86_64) PCs:
#
#   * two minimal Linux kernels (vmlinuz-x86-64 and vmlinuz-ia-32) chosen
#     automatically by Limine's ${ARCH} macro;
#   * one shared initramfs containing a 32-bit static /init (runs under both
#     kernels via CONFIG_IA32_EMULATION on x86_64) plus two statically linked
#     builds of the game (/usr/bin/minicraft-x86_64 and /usr/bin/minicraft-i686);
#   * at boot /init checks uname().machine and launches the matching binary;
#   * universal Linux framebuffer video (/dev/fb0 via simpledrm / bochs /
#     virtio-gpu / vboxvideo / vmwgfx / vesafb / efifb -- no custom UEFI/GOP
#     application) and ALSA audio (HDA / AC'97 / Ensoniq).
#
# Artifacts:
#   dist/bare/minicraft-<v>-linux.iso     hybrid multi-arch Linux ISO
#   dist/minicraft_<v>_iso-any.zip        release zip
#
# Host tools required:
#   * make, python3, autoconf/automake/libtool, pkg-config, xorriso;
#   * kernel build tools: flex, bison, bc, libelf headers (libelf-dev);
#   * an x86_64 C compiler with static libc (gcc) and an i686 C compiler with
#     static libc (gcc -m32 via gcc-multilib, or i686-linux-gnu-gcc /
#     CC_I686=...);
#   * optionally qemu-system-x86_64 / qemu-system-i386 (+ OVMF) for --run.
#
# Self-provisioning: static ALSA (x86_64 + i686), static SDL2 (x86_64 + i686,
# with the Linux framebuffer KMSDRM driver), prebuilt Limine and the Linux
# kernel source are downloaded and built into local/ automatically.
#
# Standard library only (shares config/engine.py's helpers).
# =============================================================================

import argparse
import os
import re
import shlex
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import engine  # noqa: E402
from engine import (Host, die, info, warn, has, run_ok, ncpu, read_version,  # noqa: E402
                    download, extract, single_dir, LOCAL, ROOT, DIST)

_PATCHES_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "patches")

# Pinned upstream versions.
LIMINE_VERSION = "12.11.3"
LIMINE_URL = ("https://github.com/Limine-Bootloader/Limine/"
              "releases/download/v%s/limine-binary.tar.gz" % LIMINE_VERSION)
KERNEL_VERSION = "6.1.55"
KERNEL_URL = "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-%s.tar.xz" % KERNEL_VERSION
ALSA_VERSION = "1.2.10"
ALSA_URL = ("https://github.com/alsa-project/alsa-lib/archive/"
            "refs/tags/v%s.tar.gz" % ALSA_VERSION)


# -----------------------------------------------------------------------------
# helpers & toolchain resolution
# -----------------------------------------------------------------------------

def _capture(cmd, env=None, cwd=None):
    """Run `cmd`, return its stdout (empty on failure). Never raises."""
    try:
        out = subprocess.check_output(cmd, env=env, cwd=cwd,
                                      stderr=subprocess.DEVNULL)
        return out.decode("utf-8", "replace").strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def _probe_static_cc(cc_cmd, expected_bits):
    """True when `cc_cmd` (string) can compile and statically link a minimal C
    program of pointer width `expected_bits` (32 or 64)."""
    argv = shlex.split(cc_cmd)
    if not argv or not shutil.which(argv[0]):
        return False
    probe_dir = os.path.join(LOCAL, "probe")
    os.makedirs(probe_dir, exist_ok=True)
    src = os.path.join(probe_dir, "probe_%d.c" % expected_bits)
    out = os.path.join(probe_dir, "probe_%d" % expected_bits)
    with open(src, "w") as f:
        f.write(
            "#include <stdio.h>\n"
            "_Static_assert(sizeof(void *) == %d, \"ptr size\");\n"
            "int main(void) { return 0; }\n" % (expected_bits // 8)
        )
    r = subprocess.run(argv + ["-static", src, "-o", out],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for p in (src, out):
        try:
            os.remove(p)
        except OSError:
            pass
    return r.returncode == 0


def pick_cc_x86_64():
    """Resolve an x86_64 C compiler capable of static linking."""
    override = os.environ.get("CC_X86_64", "").strip()
    if override:
        if not _probe_static_cc(override, 64):
            die("CC_X86_64='%s' cannot compile and statically link a 64-bit "
                "x86_64 binary." % override)
        return override
    for cand in ("gcc", "x86_64-linux-gnu-gcc", "cc", "clang"):
        if _probe_static_cc(cand, 64):
            return cand
    die("no x86_64 C compiler with static libc found (install gcc and "
        "libc6-dev, or set CC_X86_64=... ).")


def pick_cc_i686(cc64):
    """Resolve an i686 (32-bit) C compiler capable of static linking."""
    override = os.environ.get("CC_I686", "").strip()
    if override:
        if not _probe_static_cc(override, 32):
            die("CC_I686='%s' cannot compile and statically link a 32-bit "
                "i686 binary." % override)
        return override
    candidates = [
        cc64 + " -m32",
        "gcc -m32",
        "i686-linux-gnu-gcc",
        "i686-linux-gcc",
        "i686-linux-musl-gcc",
        "i686-pc-linux-gnu-gcc",
    ]
    seen = set()
    for cand in candidates:
        if cand in seen:
            continue
        seen.add(cand)
        if _probe_static_cc(cand, 32):
            return cand
    die("no 32-bit (i686) C compiler with static libc found.\n"
        "      On Debian/Ubuntu install 'gcc-multilib' (or 'gcc-i686-linux-gnu'),\n"
        "      on Fedora install 'glibc-static.i686 libgcc.i686', or set CC_I686=...")


def kernel_cross_prefix(cc_cmd):
    """If `cc_cmd` is a standalone cross compiler like `/path/i686-linux-gcc`,
    return its CROSS_COMPILE prefix (`/path/i686-linux-`); otherwise empty
    (the kernel Makefile drives host `gcc` with `-m32`/`-m64` itself)."""
    argv = shlex.split(cc_cmd)
    if not argv:
        return ""
    base = os.path.basename(argv[0])
    # A host compiler invoked with -m32 or bare gcc/cc/clang uses host kbuild.
    if base in ("gcc", "cc", "clang") or "-m32" in argv or "-m64" in argv:
        return ""
    if base.endswith("-gcc"):
        full = shutil.which(argv[0]) or argv[0]
        return full[:-3]  # strip trailing "gcc", keeping trailing "-"
    return ""


def autoconf_host_for(cc_cmd, arch):
    """Return a suitable --host=<triple> for autotools configure scripts."""
    argv = shlex.split(cc_cmd)
    triple = _capture(argv + ["-dumpmachine"])
    if arch == "i686":
        if triple and ("i386" in triple or "i486" in triple
                       or "i586" in triple or "i686" in triple):
            return triple
        return "i686-pc-linux-gnu"
    return triple or "x86_64-pc-linux-gnu"


# Well-known system locations for OVMF firmware (optional, for --run UEFI).
OVMF_CANDIDATES = (
    ("OVMF_CODE.fd", "OVMF_VARS.fd"),
    ("OVMF_CODE_4M.fd", "OVMF_VARS_4M.fd"),
    ("OVMF_CODE.secboot.fd", "OVMF_VARS.secboot.fd"),
    ("OVMF.fd", None),
)
OVMF_DIRS = (
    "/usr/share/OVMF",
    "/usr/share/edk2/x64",
    "/usr/share/edk2-ovmf",
    "/usr/share/ovmf",
    "/opt/local/share/OVMF",
)


def find_ovmf():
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
                os.makedirs(LOCAL, exist_ok=True)
                vars_ = os.path.join(LOCAL, "OVMF_VARS.fd")
                if not os.path.exists(vars_):
                    shutil.copyfile(code, vars_)
                return code, vars_
    return None, None


def download_ovmf(url):
    os.makedirs(LOCAL, exist_ok=True)
    ball = os.path.join(LOCAL, "OVMF.fd")
    download(url, ball)
    vars_ = os.path.join(LOCAL, "OVMF_VARS.fd")
    shutil.copyfile(ball, vars_)
    return ball, vars_


# -----------------------------------------------------------------------------
# provisioning: Limine, kernel, static ALSA (x64+i686), static SDL2 (x64+i686)
# -----------------------------------------------------------------------------

def _dl_extract(url, into):
    os.makedirs(into, exist_ok=True)
    if not os.listdir(into):
        ball = os.path.join(LOCAL, "deps", os.path.basename(url.split("?")[0]))
        download(url, ball)
        extract(ball, into)
    return single_dir(into)


def provision_limine(host_cc):
    """Download Limine's prebuilt boot images (BIOS + UEFI x64 + UEFI IA-32)
    and build the small host `limine` CLI used by `limine bios-install` to make
    the ISO bootable as a hybrid USB/CD image."""
    d = os.path.join(LOCAL, "limine")
    stamp = os.path.join(d, ".build-complete")
    if os.path.exists(stamp):
        src = single_dir(d)
        tool = os.path.join(src, "limine")
        info("Limine ready (%s)" % LIMINE_VERSION)
        return src, tool if os.path.isfile(tool) else ""

    info("downloading prebuilt Limine %s (BIOS + UEFI CD images) ..." % LIMINE_VERSION)
    src = _dl_extract(LIMINE_URL, d)
    for needed in ("limine-bios-cd.bin", "limine-uefi-cd.bin", "limine-bios.sys"):
        if not os.path.exists(os.path.join(src, needed)):
            die("the Limine download is missing %s (under %s); the release "
                "asset layout may have changed." % (needed, src))

    # Build the tiny standalone host tool `limine` (limine.c) for bios-install.
    tool = os.path.join(src, "limine")
    limine_c = os.path.join(src, "limine.c")
    if not os.path.exists(tool) and os.path.exists(limine_c):
        info("building host limine CLI (for hybrid USB/BIOS MBR install) ...")
        if not run_ok(shlex.split(host_cc) + ["-O2", limine_c, "-o", tool]):
            warn("could not compile host limine CLI; ISO will still boot from "
                 "CD-ROM (El Torito BIOS + UEFI), but hybrid USB BIOS boot "
                 "will be skipped.")
            tool = ""

    with open(stamp, "w") as f:
        f.write("ok\n")
    return src, tool if (tool and os.path.isfile(tool)) else ""


def provision_kernel():
    """Download and unpack the Linux kernel source once (shared read-only by
    both the x86_64 and i386 out-of-tree kernel builds)."""
    d = os.path.join(LOCAL, "kernel", "src")
    info("provisioning Linux %s source ..." % KERNEL_VERSION)
    return _dl_extract(KERNEL_URL, d)


def _prepare_simplefb_sdl2(src):
    """Apply the Linux framebuffer (/dev/fb0) KMSDRM replacement to the
    unpacked SDL2 source once (idempotent)."""
    kmsdrm_dir = os.path.join(src, "src", "video", "kmsdrm")

    # 1) Replace the KMSDRM video driver with the /dev/fb0 framebuffer one.
    with open(os.path.join(_PATCHES_DIR, "sdl2-simplefb-kmsdrm.c"), "r") as f:
        driver_src = f.read()
    with open(os.path.join(kmsdrm_dir, "SDL_kmsdrmvideo.c"), "w") as f:
        f.write(driver_src)

    # 2) Drop the upstream KMSDRM helpers that require EGL/libdrm/gbm/vulkan.
    for extra in ("SDL_kmsdrmdyn.c", "SDL_kmsdrmevents.c", "SDL_kmsdrmmouse.c",
                  "SDL_kmsdrmopengles.c", "SDL_kmsdrmvulkan.c"):
        p = os.path.join(kmsdrm_dir, extra)
        if os.path.exists(p):
            os.remove(p)

    # 3) Match alsa-lib >= 1.2.10's void return type for snd_pcm_info_free
    #    (GCC >= 14 rejects the mismatched function pointer assignment).
    alsa_c = os.path.join(src, "src", "audio", "alsa", "SDL_alsa_audio.c")
    with open(alsa_c, "r") as f:
        alsa_src = f.read()
    alsa_new = alsa_src.replace(
        "static int (*ALSA_snd_pcm_info_free)(snd_pcm_info_t *);",
        "static void (*ALSA_snd_pcm_info_free)(snd_pcm_info_t *);")
    if alsa_new != alsa_src:
        with open(alsa_c, "w") as f:
            f.write(alsa_new)

    # 4) Enable KMSDRM in configure without probing for EGL/libdrm/gbm.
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
    elif new not in cfg:
        die("could not locate the KMSDRM probe block in SDL2's configure "
            "(the pinned SDL2 version may have changed)")


def build_alsa_static(prefix, cc_cmd, arch):
    """Download + build a static alsa-lib for `arch` into `prefix`."""
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("static ALSA (%s) ready (%s)" % (arch, os.path.relpath(prefix, ROOT)))
        return prefix

    src = _dl_extract(ALSA_URL, os.path.join(LOCAL, "alsa-src"))
    if not os.path.exists(os.path.join(src, "configure")):
        if not run_ok(["autoreconf", "-fi"], cwd=src):
            die("autoreconf failed on alsa-lib (install autoconf, automake "
                "and libtool).")
        info("generated alsa-lib configure script with autoreconf")

    build = os.path.join(src, "build-iso-" + arch)
    os.makedirs(build, exist_ok=True)
    host_triple = autoconf_host_for(cc_cmd, arch)
    cfg = [
        "/bin/sh", os.path.join(src, "configure"),
        "--host=" + host_triple,
        "--disable-shared", "--enable-static",
        "--disable-python", "--disable-old-symbols",
        # Point runtime config lookup at the initramfs path rather than the
        # host build tree prefix, so ALSA finds /usr/share/alsa/alsa.conf.
        "--with-configdir=/usr/share/alsa",
        "--prefix=" + prefix,
        "CC=" + cc_cmd,
    ]
    info("building static alsa-lib (%s) into %s ..."
         % (arch, os.path.relpath(prefix, ROOT)))
    if not run_ok(cfg, cwd=build):
        die("static alsa-lib (%s) configure failed" % arch)
    if not run_ok(["make", "-j%d" % ncpu()], cwd=build):
        die("static alsa-lib (%s) build failed" % arch)
    # Install headers/libs into prefix, overriding configdir during install
    # so it writes under prefix/share/alsa instead of host /usr/share/alsa.
    if not run_ok(["make", "install",
                   "alsaconfigdir=" + os.path.join(prefix, "share", "alsa")],
                  cwd=build):
        die("static alsa-lib (%s) install failed" % arch)

    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def verify_sdl2_backends(prefix, arch):
    """Fail loudly unless the built static SDL2 for `arch` carries both the
    KMSDRM (/dev/fb0) video driver and the ALSA audio driver."""
    cfg_h = os.path.join(prefix, "include", "SDL2", "SDL_config.h")
    try:
        with open(cfg_h) as f:
            text = f.read()
    except OSError:
        die("static SDL2 (%s) install is missing %s" % (arch, cfg_h))

    missing = [name for name in ("SDL_VIDEO_DRIVER_KMSDRM",
                                 "SDL_AUDIO_DRIVER_ALSA")
               if not re.search(r"^#define %s 1" % name, text, re.M)]
    if missing:
        die("built SDL2 (%s) is missing required backends: %s"
            % (arch, ", ".join(missing)))

    lib = os.path.join(prefix, "lib", "libSDL2.a")
    symbols = _capture(["nm", lib])
    for marker, hint in (("KMSDRM_bootstrap", "the Linux framebuffer (KMSDRM) video driver"),
                         ("ALSA_bootstrap", "the ALSA audio driver")):
        if marker not in symbols:
            die("built static SDL2 (%s: %s) does not contain %s"
                % (arch, lib, hint))
    info("static SDL2 (%s) carries both ISO backends (kmsdrm-fb + alsa in %s)"
         % (arch, os.path.relpath(lib, ROOT)))


def build_sdl2_static(prefix, cc_cmd, arch, alsa_prefix):
    """Download + build a static SDL2 for `arch` with our /dev/fb0 KMSDRM
    driver and ALSA audio linked against `alsa_prefix` (zero host display/audio
    dev headers required)."""
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("static SDL2 (%s) ready (%s)" % (arch, os.path.relpath(prefix, ROOT)))
        return prefix

    spec = engine.SDL[2]
    src = _dl_extract(spec["url"], os.path.join(LOCAL, "sdl2-src"))
    _prepare_simplefb_sdl2(src)

    build = os.path.join(src, "build-iso-" + arch)
    os.makedirs(build, exist_ok=True)
    host_triple = autoconf_host_for(cc_cmd, arch)

    # Point configure exclusively at our per-arch static ALSA prefix so a
    # 32-bit build never picks up 64-bit host libraries or headers.
    env = dict(os.environ)
    env["PKG_CONFIG_LIBDIR"] = os.path.join(alsa_prefix, "lib", "pkgconfig")
    env["PKG_CONFIG_PATH"] = env["PKG_CONFIG_LIBDIR"]

    cfg = ["/bin/sh", os.path.join(src, "configure")] + spec["config"] + [
        "--host=" + host_triple,
        "--disable-shared", "--enable-static",
        "--enable-video-kmsdrm", "--disable-kmsdrm-shared",
        "--enable-alsa", "--disable-alsa-shared",
        "--with-alsa-prefix=" + os.path.join(alsa_prefix, "lib"),
        "--with-alsa-inc-prefix=" + os.path.join(alsa_prefix, "include"),
        "--disable-video-x11", "--disable-video-wayland",
        "--disable-video-opengl", "--disable-video-opengles",
        "--disable-video-vulkan", "--disable-video-rpi",
        "--disable-pulseaudio", "--disable-jack", "--disable-sndio",
        "--disable-pipewire", "--disable-esd", "--disable-arts",
        "--disable-nas", "--disable-oss",
        "--disable-dbus", "--disable-ibus", "--disable-fcitx",
        "--disable-libudev",
        "--prefix=" + prefix,
        "CC=" + cc_cmd,
        "CPPFLAGS=-I" + os.path.join(alsa_prefix, "include"),
        "LDFLAGS=-L" + os.path.join(alsa_prefix, "lib"),
    ]
    if arch == "i686":
        # Work around glibc 2.38/2.39 i386 bug (Ubuntu 24.04 Noble LP#2036283,
        # Debian #1070872): libm.a omitted fmod/fmodf while libm.so still
        # exports them, so configure detects HAVE_FMOD/HAVE_FMODF dynamically
        # and the final `-static` link fails. Force SDL2's built-in
        # SDL_uclibc_fmod fallback instead.
        cfg += ["ac_cv_func_fmod=no", "ac_cv_func_fmodf=no"]
    info("building static SDL2 (%s: framebuffer + ALSA) into %s ..."
         % (arch, os.path.relpath(prefix, ROOT)))
    if not run_ok(cfg, env=env, cwd=build):
        die("static SDL2 (%s) configure failed" % arch)
    if not run_ok(["make", "-j%d" % ncpu()], env=env, cwd=build):
        die("static SDL2 (%s) build failed" % arch)
    if not run_ok(["make", "install"], env=env, cwd=build):
        die("static SDL2 (%s) install failed" % arch)

    verify_sdl2_backends(prefix, arch)
    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def _pkg_static(prefix, pkg):
    pc = os.path.join(prefix, "lib", "pkgconfig")
    env = dict(os.environ)
    env["PKG_CONFIG_LIBDIR"] = pc
    env["PKG_CONFIG_PATH"] = pc
    libs = _capture(["pkg-config", "--static", "--libs", pkg], env=env)
    if libs:
        return libs
    return "-L" + os.path.join(prefix, "lib")


def resolve_alsa(arch, cc_cmd):
    env_key = "MINICRAFT_ALSA_" + arch.upper()
    prefix = os.environ.get(env_key)
    if prefix:
        info("using ALSA (%s) from %s: %s" % (arch, env_key, prefix))
    else:
        prefix = build_alsa_static(os.path.join(LOCAL, "alsa-" + arch),
                                   cc_cmd, arch)
    libs = _pkg_static(prefix, "alsa")
    if "-lasound" not in libs:
        libs = (libs + " -lasound").strip()
    return prefix, libs


def resolve_sdl2(arch, cc_cmd, alsa_prefix):
    env_key = "MINICRAFT_SDL2_" + arch.upper()
    prefix = os.environ.get(env_key)
    if prefix:
        info("using SDL2 (%s) from %s: %s" % (arch, env_key, prefix))
    else:
        prefix = build_sdl2_static(os.path.join(LOCAL, "sdl2-" + arch),
                                   cc_cmd, arch, alsa_prefix)
    inc = os.path.join(prefix, "include")
    lib_a = os.path.join(prefix, "lib", "libSDL2.a")
    libs = _pkg_static(prefix, "sdl2")
    # Drop any unused DRM/GBM/EGL/udev flags sdl2.pc may list: the patched
    # KMSDRM driver writes directly to /dev/fb0 and reads /dev/input via evdev.
    dropped = ("-ldrm", "-lgbm", "-ludev", "-lEGL", "-lvulkan", "-lGLESv2",
               "-lwayland-client", "-lwayland-egl")
    kept = [t for t in libs.split() if t not in dropped]
    libs = " ".join(kept)
    if "-lSDL2" not in libs:
        libs = (libs + " -lSDL2").strip()
    return inc, libs, lib_a


def resolve_xorriso():
    x = shutil.which("xorriso")
    if not x:
        die("xorriso not found -- install 'xorriso' to assemble the hybrid ISO.")
    return x


# -----------------------------------------------------------------------------
# env + build info
# -----------------------------------------------------------------------------

def write_env(path, **vals):
    os.makedirs(LOCAL, exist_ok=True)
    with open(path, "w") as f:
        f.write("# Generated by config/bare/build.py -- do not edit.\n")
        for k, v in vals.items():
            f.write("%s := %s\n" % (k, v or ""))
    info("wrote " + os.path.relpath(path, ROOT))


def write_build_info(cc64, cc32, host, iso_name, iso_present):
    d = os.path.join(DIST, "bare")
    os.makedirs(d, exist_ok=True)
    lines = [
        "Minicraft %s -- bootable multi-arch Linux ISO" % read_version(),
        "",
        "built on   : %s" % host.describe(),
        "toolchains : x86_64='%s'  i686='%s'" % (cc64, cc32),
        "",
        "contents :",
        "  %-32s %s" % (iso_name, "ok" if iso_present else "absent"),
        "  %-32s ok" % "BUILD_INFO.txt",
        "",
        "How it boots:",
        "  * Hybrid Limine ISO (CD-ROM + USB via dd/Rufus/Etcher).",
        "  * Supports Legacy BIOS (i686 and x86_64), UEFI x64 and UEFI IA-32.",
        "  * Limine selects /boot/vmlinuz-x86-64 or /boot/vmlinuz-ia-32 via ${ARCH}.",
        "  * Shared /boot/initramfs.cpio.gz holds a 32-bit static /init plus both",
        "    /usr/bin/minicraft-x86_64 and /usr/bin/minicraft-i686; /init inspects",
        "    uname().machine and starts the matching binary.",
        "  * Video: Linux /dev/fb0 framebuffer (simpledrm / bochs / virtio-gpu /",
        "    cirrus / vboxvideo / vmwgfx / vesafb / efifb).",
        "  * Audio: ALSA (Intel HDA, AC'97 intel8x0, Ensoniq ens1371).",
        "",
        "Test in QEMU:",
        "  make -C config/bare run              # x86_64 (UEFI if OVMF present, else BIOS)",
        "  BIOS=1 make -C config/bare run       # x86_64 (SeaBIOS)",
        "  ARCH=i686 make -C config/bare run    # i686 32-bit CPU (SeaBIOS)",
    ]
    with open(os.path.join(d, "BUILD_INFO.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")


# -----------------------------------------------------------------------------
# main
# -----------------------------------------------------------------------------

def main(argv):
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except (AttributeError, ValueError):
        pass

    ap = argparse.ArgumentParser(
        description="minicraft bootable multi-arch Linux ISO build "
                    "(BIOS + UEFI, i686 + x86_64)")
    ap.add_argument("--run", action="store_true",
                    help="boot the built ISO in QEMU afterwards")
    ap.add_argument("--iso", action="store_true",
                    help="(default, kept for backwards compatibility)")
    ap.add_argument("--no-zip", action="store_true",
                    help="skip the release zip")
    ap.add_argument("--keep-local", action="store_true",
                    help="do not delete local/ when done")
    ap.add_argument("--ovmf-url", metavar="URL",
                    help="download a combined OVMF.fd from URL for --run")
    args = ap.parse_args(argv)

    host = Host.detect()
    info("host: " + host.describe())
    if host.family != "linux":
        die("the bootable Linux ISO build requires a Linux host "
            "(host: %s)." % host.describe())

    for tool, hint in (
        ("make", "install 'make'"),
        ("python3", "install 'python3'"),
        ("xorriso", "install 'xorriso' (assembles the hybrid ISO)"),
        ("pkg-config", "install 'pkg-config'"),
        ("flex", "install 'flex' (kernel build dependency)"),
        ("bison", "install 'bison' (kernel build dependency)"),
        ("bc", "install 'bc' (kernel build dependency)"),
    ):
        if not has(tool):
            die("%s not found -- %s." % (tool, hint))

    cc64 = pick_cc_x86_64()
    cc32 = pick_cc_i686(cc64)
    kcc64 = kernel_cross_prefix(cc64)
    kcc32 = kernel_cross_prefix(cc32)
    info("cc x86_64 : %s%s" % (cc64, " (kernel CROSS_COMPILE=%s)" % kcc64 if kcc64 else ""))
    info("cc i686   : %s%s" % (cc32, " (kernel CROSS_COMPILE=%s)" % kcc32 if kcc32 else ""))

    info("provisioning ISO inputs (ALSA x64/i686 + SDL2 x64/i686 + Limine + Linux kernel) ...")
    alsa64_prefix, alsa64_libs = resolve_alsa("x86_64", cc64)
    alsa32_prefix, alsa32_libs = resolve_alsa("i686", cc32)
    sdl64_inc, sdl64_libs, sdl64_a = resolve_sdl2("x86_64", cc64, alsa64_prefix)
    sdl32_inc, sdl32_libs, sdl32_a = resolve_sdl2("i686", cc32, alsa32_prefix)
    limine_dir, limine_tool = provision_limine(cc64)
    kernel_src = provision_kernel()
    xorriso = resolve_xorriso()

    alsa_share = os.path.join(alsa64_prefix, "share", "alsa")
    if not os.path.isdir(alsa_share):
        alsa_share = ""

    # QEMU + OVMF (only required when --run is passed).
    qemu64 = shutil.which("qemu-system-x86_64") or ""
    qemu32 = shutil.which("qemu-system-i386") or ""
    ovmf_code, ovmf_vars = find_ovmf()
    if args.run:
        if os.environ.get("ARCH") == "i686":
            if not qemu32:
                die("qemu-system-i386 not found -- install qemu-system-x86.")
        else:
            if not qemu64:
                die("qemu-system-x86_64 not found -- install qemu-system-x86.")
            if not ovmf_code and args.ovmf_url:
                info("no system OVMF; downloading from " + args.ovmf_url)
                ovmf_code, ovmf_vars = download_ovmf(args.ovmf_url)

    env_path = os.path.join(LOCAL, "env-bare.mk")
    write_env(
        env_path,
        CC_X86_64=cc64,
        CC_I686=cc32,
        KERNEL_CC_X86_64=kcc64,
        KERNEL_CC_I686=kcc32,
        SDL2_INC_X86_64=sdl64_inc,
        SDL2_LIBS_X86_64=sdl64_libs,
        ALSA_LIBS_X86_64=alsa64_libs,
        SDL2_LIB_A_64=sdl64_a,
        SDL2_INC_I686=sdl32_inc,
        SDL2_LIBS_I686=sdl32_libs,
        ALSA_LIBS_I686=alsa32_libs,
        SDL2_LIB_A_32=sdl32_a,
        ALSA_SHARE=alsa_share,
        KERNEL_SRC=kernel_src,
        LIMINE_DIR=limine_dir,
        LIMINE_TOOL=limine_tool,
        XORRISO=xorriso,
        QEMU_X86_64=qemu64,
        QEMU_I386=qemu32,
        OVMF_CODE=ovmf_code or "",
        OVMF_VARS=ovmf_vars or "",
    )

    bare_dir = os.path.join(ROOT, "config", "bare")
    if not run_ok(["make", "-C", bare_dir, "iso"]):
        die("make iso failed")

    iso_name = "minicraft-%s-linux.iso" % read_version()
    iso_path = os.path.join(DIST, "bare", iso_name)
    if not os.path.exists(iso_path):
        die("expected ISO not produced: " + iso_path)
    info("built " + os.path.relpath(iso_path, ROOT))

    write_build_info(cc64, cc32, host, iso_name, True)
    if not args.no_zip:
        if not run_ok(["make", "-C", bare_dir, "zip"]):
            die("make zip failed")

    if args.run:
        if not run_ok(["make", "-C", bare_dir, "run"]):
            die("run failed")

    if args.keep_local:
        info("keeping local/ (use --keep-local next time to reuse it)")
    else:
        info("cleaning local/ ...")
        shutil.rmtree(LOCAL, ignore_errors=True)

    info("done. artifacts in dist/bare/ (zip: dist/minicraft_%s_iso-any.zip)"
         % read_version())


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except SystemExit:
        raise
    except Exception:
        import traceback
        traceback.print_exc()
        die("unexpected error (traceback above). Re-run the build; if it "
            "persists, the lines above this message identify the cause.")
