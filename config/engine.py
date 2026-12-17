#!/usr/bin/env python3
# =============================================================================
# engine.py -- the shared build engine behind every config/<platform>/build.py
#
# What it does, in order:
#   1. detects the host (Linux / MSYS2 / Windows / macOS, arch),
#   2. checks the toolchain the platform needs (clear per-OS hints on miss),
#   3. for each variant, makes its SDL version available: system install
#      first, otherwise the source is downloaded into ./local, built with
#      that variant's compiler and kept there for the run,
#   4. writes ./local/env-<platform>.mk with everything resolved,
#   5. hands off to config/<platform>/Makefile (which compiles every variant
#      through ../.. /scripts/minicraft.mk and packs the release zip),
#   6. deletes ./local again unless --keep-local was given.
#
# Standard library only, so it runs on a bare MSYS2 or macOS python as well.
# =============================================================================

import argparse
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOCAL = os.path.join(ROOT, "local")
DIST = os.path.join(ROOT, "dist")
BUILD = os.path.join(ROOT, "build")


# -----------------------------------------------------------------------------
# logging
# -----------------------------------------------------------------------------

def info(msg):
    print("[minicraft] " + msg)


def warn(msg):
    print("[minicraft] WARN: " + msg, file=sys.stderr)


def die(msg, code=1):
    print("[minicraft] ERROR: " + msg, file=sys.stderr)
    sys.exit(code)


def run(cmd, env=None, cwd=None):
    """Run a command, streaming its output. Returns the exit code."""
    info("$ " + " ".join(cmd))
    return subprocess.call(cmd, env=env, cwd=cwd)


def run_ok(cmd, env=None, cwd=None):
    return run(cmd, env=env, cwd=cwd) == 0


def have_packages(pkgs):
    """True when every pkg-config package is visible to the SYSTEM
    pkg-config (no PKG_CONFIG_PATH overrides)."""
    if not has("pkg-config"):
        return False
    return subprocess.call(
        ["pkg-config", "--exists"] + list(pkgs),
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0


def has(name):
    return shutil.which(name) is not None


def ncpu():
    return os.cpu_count() or 2


# -----------------------------------------------------------------------------
# host detection
# -----------------------------------------------------------------------------

def gnu_make(host):
    """GNU Make executable for this host (BSD systems ship BSD make as 'make'
    and install GNU Make as 'gmake')."""
    if host.family in ("freebsd", "openbsd", "netbsd"):
        return "gmake" if has("gmake") else ""
    return "make" if has("make") else ""


class Host:
    def __init__(self, family, arch, msystem=""):
        self.family = family      # linux | msys2 | windows | darwin | freebsd | openbsd | netbsd
        self.arch = arch          # x64 | i686 | arm64 | arm | riscv64
        self.msystem = msystem    # UCRT64 / MINGW32 / ... (MSYS2 only)

    @classmethod
    def detect(cls):
        msystem = os.environ.get("MSYSTEM", "")
        uname = platform.uname().system
        if msystem in ("UCRT64", "CLANG64", "MINGW64", "MINGW32", "CLANG32"):
            family = "msys2"
        elif uname == "Linux":
            family = "linux"
        elif uname == "Darwin":
            family = "darwin"
        elif uname == "FreeBSD":
            family = "freebsd"
        elif uname == "OpenBSD":
            family = "openbsd"
        elif uname == "NetBSD":
            family = "netbsd"
        elif uname == "Windows":
            family = "windows"
        else:
            family = uname.lower()

        machine = platform.machine().lower()
        if machine in ("x86_64", "amd64"):
            arch = "x64"
        elif machine in ("i386", "i486", "i586", "i686"):
            arch = "i686"
        elif machine in ("arm64", "aarch64"):
            arch = "arm64"
        elif machine.startswith("arm"):
            arch = "arm"
        elif machine == "riscv64":
            arch = "riscv64"
        else:
            arch = machine
        return cls(family, arch, msystem)

    def describe(self):
        if self.family == "msys2":
            return "MSYS2 (%s) %s" % (self.msystem, self.arch)
        return self.family + " " + self.arch


# -----------------------------------------------------------------------------
# downloads into ./local
# -----------------------------------------------------------------------------

def download(url, dest, retries=3):
    """Download `url` to `dest` (cached). Transient network failures are
    retried with backoff - a single hiccup on the runner's egress must not
    re-run a whole multi-hour matrix. HTTP errors (404, 403, ...) are
    permanent and fail at once with the status code in the message."""
    if os.path.exists(dest) and os.path.getsize(dest) > 0:
        info("have " + os.path.basename(dest) + " (cached in local/)")
        return
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    tmp = dest + ".part"
    last_err = ""
    for attempt in range(1, retries + 1):
        if attempt == 1:
            info("download " + url)
        else:
            info("download %s (retry %d/%d)"
                 % (url, attempt - 1, retries - 1))
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "minicraft-build"})
            with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as f:
                shutil.copyfileobj(r, f)
            os.replace(tmp, dest)
            if os.path.getsize(dest) == 0:
                raise OSError("downloaded file is empty: " + url)
            return
        except urllib.error.HTTPError as e:
            die("download failed (HTTP %s, permanent - not retrying): %s"
                % (e.code, url))
        except (OSError, ValueError) as e:
            # URLError, socket.timeout, content errors, ...: retryable.
            last_err = "%s: %s" % (type(e).__name__, e)
            try:
                if os.path.exists(tmp):
                    os.remove(tmp)
            except OSError:
                pass
            if attempt < retries:
                wait = 5 * attempt
                warn("download failed (%s); retrying in %ds ..."
                     % (last_err, wait))
                time.sleep(wait)
    die("download failed after %d attempts: %s (last error: %s)"
        % (retries, url, last_err))


def extract(tarball, into, member=None):
    """Extract a .tar.gz/.tar.bz2/.zip into `into`. Returns nothing; the
    caller finds the extracted tree (usually a single top dir)."""
    info("extract " + os.path.basename(tarball))
    if tarball.endswith(".zip"):
        with zipfile.ZipFile(tarball) as z:
            z.extractall(into)
    else:
        with tarfile.open(tarball) as t:
            t.extractall(into)


def single_dir(path):
    entries = [e for e in os.listdir(path) if not e.startswith(".")]
    if len(entries) == 1 and os.path.isdir(os.path.join(path, entries[0])):
        return os.path.join(path, entries[0])
    return path


# -----------------------------------------------------------------------------
# SDL availability and local builds
# -----------------------------------------------------------------------------

# Per-version source pins for local builds. CI and dedicated platform
# scripts manage their own SDL pins separately.
SDL = {
    1: {
        "tag": "SDL-1.2.15",
        "url": "https://libsdl.org/release/SDL-1.2.15.tar.gz",
        "pc": "sdl1.2",              # pkg-config name (rarely present)
        "header": "SDL/SDL.h",
        "config": ["--disable-examples", "--disable-tests"],
    },
    2: {
        "tag": "SDL2-2.32.10",
        "url": "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz",
        "pc": "sdl2",
        "header": "SDL2/SDL.h",
        "config": ["--disable-examples", "--disable-tests"],
    },
    3: {
        "tag": "SDL3-3.4.22",
        "url": "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz",
        "pc": "sdl3",
        "header": "SDL3/SDL.h",
        "config": None,              # CMake only
    },
}

CMAKE_VER = "3.31.6"


def cmake_name_for(host):
    if host.family == "linux":
        if host.arch == "arm64":
            return "cmake-%s-linux-aarch64.tar.gz" % CMAKE_VER, ".tar.gz"
        return "cmake-%s-linux-x86_64.tar.gz" % CMAKE_VER, ".tar.gz"
    if host.family == "windows" or host.family == "msys2":
        return "cmake-%s-windows-x86_64.zip" % CMAKE_VER, ".zip"
    if host.family == "darwin":
        return "cmake-%s-macos-universal.tar.gz" % CMAKE_VER, ".tar.gz"
    die("no local CMake package for host: " + host.family)


def ensure_cmake(host):
    """System cmake first; otherwise a pinned local copy in local/. Returns
    the cmake executable path."""
    if has("cmake"):
        return shutil.which("cmake")
    name, _ = cmake_name_for(host)
    url = "https://github.com/Kitware/CMake/releases/download/v%s/%s" % (CMAKE_VER, name)
    ball = os.path.join(LOCAL, "deps", name)
    download(url, ball)
    into = os.path.join(LOCAL, "deps", "cmake")
    if not os.path.isdir(into):
        os.makedirs(into, exist_ok=True)
        extract(ball, into)
    root = single_dir(into)
    for rel in (
            os.path.join("bin", "cmake" if host.family != "windows" else "cmake.exe"),
            os.path.join(root, "bin", "cmake" if host.family != "windows" else "cmake.exe"),
    ):
        if os.path.exists(rel):
            return rel
    for base, dirs, files in os.walk(into):
        for f in files:
            if f in ("cmake", "cmake.exe"):
                return os.path.join(base, f)
    die("CMake extracted but the binary was not found under " + into)


def cc_triple(cc_args):
    """Target triple of the compiler (e.g. x86_64-w64-mingw32ucrt), for
    --host / CMAKE_SYSTEM_NAME decisions. Empty when unknown."""
    try:
        out = subprocess.run(cc_args + ["-dumpmachine"],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return out.stdout.decode(errors="ignore").strip()
    except (OSError, IndexError):
        return ""


def sdl_system_found(cc_args, ver):
    """True when the compiler `cc_args` can find SDL `ver`'s header on its
    own search paths (or via system pkg-config for native toolchains, which is
    needed on BSDs where packages live in /usr/local or /usr/pkg)."""
    os.makedirs(os.path.join(LOCAL, "probe"), exist_ok=True)
    fn = os.path.join(LOCAL, "probe", "probe_sdl.c")
    with open(fn, "w") as f:
        f.write("#include <%s>\nint main(void){return 0;}\n" % SDL[ver]["header"])
    cflags = []
    triple = cc_triple(cc_args)
    if ("mingw" not in triple) and ("windows" not in triple):
        pc = SDL[ver]["pc"]
        if has("pkg-config") and subprocess.call(
                ["pkg-config", "--exists", pc],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0:
            cflags = subprocess.run(
                ["pkg-config", "--cflags", pc],
                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL
            ).stdout.decode(errors="ignore").split()
    r = subprocess.run(cc_args + cflags + ["-E", fn],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        os.remove(fn)
    except OSError:
        pass
    return r.returncode == 0


FALLBACK_LIBS = {1: "-lSDL", 2: "-lSDL2", 3: "-lSDL3"}


def sdl_link_found(cc_args, ver):
    """Stronger check for 32-bit variants: a header may be shared between
    the 64-bit and 32-bit search paths, but only a real link proves the
    32-bit library exists. Compiles and links a tiny SDL_Init() probe."""
    probe_dir = os.path.join(LOCAL, "probe")
    os.makedirs(probe_dir, exist_ok=True)
    fn = os.path.join(probe_dir, "probe_link.c")
    with open(fn, "w") as f:
        f.write("#include <%s>\nint main(void){return SDL_Init(0) ? 1 : 0;}\n"
                % SDL[ver]["header"])
    pc = SDL[ver]["pc"]
    libs = []
    if has("pkg-config") and run_ok(["pkg-config", "--exists", pc]):
        libs = subprocess.run(["pkg-config", "--libs", pc],
                              stdout=subprocess.PIPE).stdout.decode().split()
    else:
        libs = [FALLBACK_LIBS[ver]]
    out = subprocess.run(cc_args + [fn, "-o", os.path.join(probe_dir, "probe_link")] + libs,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return out.returncode == 0


def sdl_local_dir(host, tc_tag, ver):
    # Include the source tag so --keep-local cannot reuse an older SDL.
    return os.path.join(LOCAL, "%s-%s-%s" % (SDL[ver]["tag"], tc_tag, host.arch))


def prepare_linux_cross_sysroot(sysroot):
    """Build an isolated multimedia header + SONAME sysroot for Linux
    cross-compiles of static SDL3 (only arch-independent headers and .so
    symlinks for dlopen SONAME discovery; never host libc/bits headers)."""
    if os.path.isdir(sysroot):
        shutil.rmtree(sysroot)
    inc_dst = os.path.join(sysroot, "include")
    lib_dst = os.path.join(sysroot, "lib")
    pc_dst = os.path.join(lib_dst, "pkgconfig")
    bin_dst = os.path.join(sysroot, "bin")
    share_dst = os.path.join(sysroot, "share")
    for d in (inc_dst, lib_dst, pc_dst, bin_dst, share_dst):
        os.makedirs(d, exist_ok=True)

    for entry in (
        "X11", "xcb", "drm", "libdrm", "xf86drm.h", "xf86drmMode.h", "gbm.h",
        "alsa", "pulse", "xkbcommon", "EGL", "KHR", "GL", "GLES", "GLES2", "GLES3",
    ):
        src = os.path.join("/usr/include", entry)
        dst = os.path.join(inc_dst, entry)
        if os.path.isdir(src):
            shutil.copytree(src, dst, symlinks=True)
        elif os.path.isfile(src):
            shutil.copy2(src, dst)

    try:
        for name in os.listdir("/usr/include"):
            if name.startswith("wayland-") and name.endswith(".h"):
                shutil.copy2(os.path.join("/usr/include", name), os.path.join(inc_dst, name))
    except OSError:
        pass

    if os.path.exists("/usr/bin/wayland-scanner"):
        os.symlink("/usr/bin/wayland-scanner", os.path.join(bin_dst, "wayland-scanner"))
    if os.path.isdir("/usr/share/wayland-protocols"):
        os.symlink("/usr/share/wayland-protocols", os.path.join(share_dst, "wayland-protocols"))

    host_libdir = ""
    if has("dpkg-architecture"):
        r = subprocess.run(["dpkg-architecture", "-qDEB_HOST_MULTIARCH"],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        if r.returncode == 0:
            cand = os.path.join("/usr/lib", r.stdout.decode(errors="ignore").strip())
            if os.path.isdir(cand):
                host_libdir = cand
    if not host_libdir:
        for cand in ("/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu",
                     "/usr/lib64", "/usr/lib"):
            if os.path.isdir(cand):
                host_libdir = cand
                break

    if host_libdir:
        try:
            for name in os.listdir(host_libdir):
                if name.startswith("lib") and ".so" in name:
                    dst = os.path.join(lib_dst, name)
                    if not os.path.lexists(dst):
                        os.symlink(os.path.join(host_libdir, name), dst)
        except OSError:
            pass

    for pcdir in (os.path.join(host_libdir, "pkgconfig") if host_libdir else "",
                  "/usr/share/pkgconfig"):
        if not pcdir or not os.path.isdir(pcdir):
            continue
        for name in os.listdir(pcdir):
            if not name.endswith(".pc"):
                continue
            src = os.path.join(pcdir, name)
            if not os.path.isfile(src):
                continue
            txt = open(src, errors="ignore").read()
            txt = re.sub(r"(?m)^prefix=.*$", "prefix=" + sysroot, txt)
            txt = re.sub(r"(?m)^exec_prefix=.*$", "exec_prefix=" + sysroot, txt)
            txt = re.sub(r"(?m)^includedir=.*$", "includedir=" + inc_dst, txt)
            txt = re.sub(r"(?m)^libdir=.*$", "libdir=" + lib_dst, txt)
            txt = txt.replace("/usr/include", inc_dst)
            if host_libdir:
                txt = txt.replace(host_libdir, lib_dst)
            open(os.path.join(pc_dst, name), "w").write(txt)

    return pc_dst


def linux_target_proc(cc_args, triple, host):
    """Map a Linux compiler / triple to CMake's CMAKE_SYSTEM_PROCESSOR."""
    if "-m32" in cc_args:
        return "i686"
    arch = triple.split("-", 1)[0] if triple else ""
    if arch in ("x86_64", "amd64"):
        return "x86_64"
    if arch in ("i386", "i486", "i586", "i686"):
        return "i686"
    if arch in ("aarch64", "arm64"):
        return "aarch64"
    if arch.startswith("arm"):
        return "armv7l"
    if arch == "riscv64":
        return "riscv64"
    return {
        "x64": "x86_64", "i686": "i686", "arm64": "aarch64",
        "arm": "armv7l", "riscv64": "riscv64",
    }.get(host.arch, host.arch)


def build_sdl_local(cc_args, ver, tc_tag, host):
    """Download + build SDL `ver` into local/ for this compiler. Idempotent
    (a stamp file marks a finished build). Returns the install prefix."""
    prefix = sdl_local_dir(host, tc_tag, ver)
    stamp = os.path.join(prefix, ".build-complete")
    if os.path.exists(stamp):
        info("SDL%d ready (local, %s)" % (ver, tc_tag))
        return prefix

    info("building SDL%d locally into %s (compiler: %s)"
         % (ver, os.path.relpath(prefix, ROOT), " ".join(cc_args)))
    os.makedirs(LOCAL, exist_ok=True)
    spec = SDL[ver]
    ball = os.path.join(LOCAL, "deps", os.path.basename(spec["url"]))
    download(spec["url"], ball)
    src_root = os.path.join(LOCAL, "sdl-src-%s" % spec["tag"])
    if not os.path.isdir(src_root):
        os.makedirs(src_root, exist_ok=True)
        extract(ball, src_root)
    src = single_dir(src_root)
    if not os.path.isdir(src):
        die("SDL source tree not found under " + src_root)

    triple = cc_triple(cc_args)
    cross = ("mingw" in triple) or ("windows" in triple)

    if ver == 3:
        cmake = ensure_cmake(host)
        build = os.path.join(src, "build-local-" + tc_tag)
        os.makedirs(build, exist_ok=True)
        cfg = [
            cmake, "-S", src, "-B", build,
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_INSTALL_PREFIX=" + prefix,
            "-DCMAKE_INSTALL_LIBDIR=lib",
            "-DSDL_SHARED=ON", "-DSDL_STATIC=OFF",
            "-DSDL_TESTS=OFF", "-DSDL_EXAMPLES=OFF",
            "-DSDL_INSTALL_DOCS=OFF",
            "-DSDL_WERROR=OFF",
            "-DCMAKE_C_COMPILER=" + cc_args[0],
        ]
        cfg_env = None
        if host.family == "darwin" and not cross:
            # macOS builds static SDL3 per architecture (arm64 / x86_64) via
            # CMAKE_OSX_ARCHITECTURES + CMAKE_OSX_DEPLOYMENT_TARGET so the
            # resulting binary carries zero Homebrew dylib dependencies.
            cfg = [("-DSDL_SHARED=OFF" if x == "-DSDL_SHARED=ON"
                    else "-DSDL_STATIC=ON" if x == "-DSDL_STATIC=OFF" else x)
                   for x in cfg]
            i = 1
            extra = []
            while i < len(cc_args):
                tok = cc_args[i]
                if tok == "-arch" and i + 1 < len(cc_args):
                    cfg.append("-DCMAKE_OSX_ARCHITECTURES=" + cc_args[i + 1])
                    i += 2
                elif tok.startswith("-mmacosx-version-min="):
                    cfg.append("-DCMAKE_OSX_DEPLOYMENT_TARGET=" + tok.split("=", 1)[1])
                    i += 1
                else:
                    extra.append(tok)
                    i += 1
            if extra:
                extra_flags = " ".join(extra)
                cfg.append("-DCMAKE_C_FLAGS=" + extra_flags)
                cfg.append("-DCMAKE_EXE_LINKER_FLAGS=" + extra_flags)
        elif len(cc_args) > 1:
            extra_flags = " ".join(cc_args[1:])
            cfg.append("-DCMAKE_C_FLAGS=" + extra_flags)
            cfg.append("-DCMAKE_EXE_LINKER_FLAGS=" + extra_flags)
            cfg.append("-DCMAKE_SHARED_LINKER_FLAGS=" + extra_flags)
        if cross:
            cfg.append("-DCMAKE_SYSTEM_NAME=Windows")
            if "aarch64" in triple or "arm64" in triple:
                cfg.append("-DCMAKE_SYSTEM_PROCESSOR=ARM64")
            elif "i686" in triple or "i386" in triple:
                cfg.append("-DCMAKE_SYSTEM_PROCESSOR=i686")
            else:
                cfg.append("-DCMAKE_SYSTEM_PROCESSOR=AMD64")
            # Windows binaries link with -static, so libSDL3.a must be installed.
            cfg = [("-DSDL_STATIC=ON" if x == "-DSDL_STATIC=OFF" else x) for x in cfg]
            rc = re.sub(r"(gcc|clang)$", "windres", cc_args[0])
            if rc != cc_args[0] and has(rc):
                cfg.append("-DCMAKE_RC_COMPILER=" + rc)
        elif host.family == "linux":
            # Linux builds static libSDL3.a with runtime dlopen() for display
            # and audio backends so the resulting binary does not depend on
            # libSDL3.so at runtime.
            cfg = [("-DSDL_SHARED=OFF" if x == "-DSDL_SHARED=ON"
                    else "-DSDL_STATIC=ON" if x == "-DSDL_STATIC=OFF" else x)
                   for x in cfg]
            host_proc = {
                "x64": "x86_64", "i686": "i686", "arm64": "aarch64",
                "arm": "armv7l", "riscv64": "riscv64",
            }.get(host.arch, host.arch)
            target_proc = linux_target_proc(cc_args, triple, host)
            linux_cross = (target_proc != host_proc) or ("-m32" in cc_args)

            if linux_cross:
                sysroot = os.path.join(LOCAL, "cross-sysroot-" + tc_tag)
                pc_dir = prepare_linux_cross_sysroot(sysroot)
                cfg_env = dict(os.environ)
                cfg_env["PKG_CONFIG_LIBDIR"] = pc_dir
                cfg_env["PKG_CONFIG_PATH"] = pc_dir
                cfg.extend([
                    "-DCMAKE_SYSTEM_NAME=Linux",
                    "-DCMAKE_SYSTEM_PROCESSOR=" + target_proc,
                    "-DCMAKE_FIND_ROOT_PATH=" + sysroot,
                    "-DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER",
                    "-DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY",
                    "-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY",
                    "-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY",
                    "-DSDL_PIPEWIRE=OFF",
                    "-DSDL_LIBUDEV=OFF",
                    "-DSDL_DBUS=OFF",
                ])

            # Disable optional non-core backends that could pull extra links or
            # missing headers on minimal hosts.
            cfg.extend([
                "-DSDL_WAYLAND_LIBDECOR=OFF",
                "-DSDL_LIBURING=OFF",
                "-DSDL_HIDAPI_LIBUSB=OFF",
                "-DSDL_JACK=OFF",
                "-DSDL_SNDIO=OFF",
                "-DSDL_FRIBIDI=OFF",
                "-DSDL_LIBTHAI=OFF",
                "-DSDL_IBUS=OFF",
                "-DSDL_OSS=OFF",
            ])

            # Probe each backend with system pkg-config and switch off only
            # what is absent, so a full desktop gets a full SDL while a
            # minimal box still gets a buildable one.
            for opt, pkgs in (
                ("SDL_X11", ("x11", "xext", "xfixes", "xrandr", "xcursor",
                             "xscrnsaver", "xi", "xtst")),
                ("SDL_WAYLAND", ("wayland-client", "wayland-protocols",
                                 "libxkbcommon")),
                ("SDL_KMSDRM", ("libdrm", "gbm")),
                ("SDL_ALSA", ("alsa",)),
                ("SDL_PULSEAUDIO", ("libpulse",)),
                ("SDL_PIPEWIRE", ("libpipewire-0.3",)),
            ):
                if ("-D%s=OFF" % opt) not in cfg and not have_packages(pkgs):
                    cfg.append("-D%s=OFF" % opt)
            if "-DSDL_X11=OFF" in cfg and "-DSDL_WAYLAND=OFF" in cfg:
                cfg.append("-DSDL_UNIX_CONSOLE_BUILD=ON")
        if not run_ok(cfg, env=cfg_env, cwd=None):
            die("SDL3 CMake configure failed")
        if not run_ok(["make", "-j%d" % ncpu()], env=cfg_env, cwd=build):
            die("SDL3 CMake build failed")
        if not run_ok(["make", "install"], env=cfg_env, cwd=build):
            die("SDL3 CMake install failed")
    else:
        build = os.path.join(src, "build-local-" + tc_tag)
        os.makedirs(build, exist_ok=True)
        cfg = ["/bin/sh", os.path.join(src, "configure")] + spec["config"]
        cfg.append("--prefix=" + prefix)
        if ver == 1 and host.family == "linux":
            # SDL 1.2.15 (2012) does not compile its X11 dynamic loader
            # against current libx11 headers (conflicting _XData32). The
            # Linux variants run on the framebuffer (FB=1 -> fbcon), so
            # X11 is dropped from local builds; desktop X11 users get the
            # distro's libsdl1.2-dev instead.
            cfg.append("--disable-video-x11")
        if cc_args:
            cfg.append("CC=" + " ".join(cc_args))
        if triple:
            # Without --host, configure assumes the build machine's triple,
            # which is wrong for cross compilers (headers found, targets not).
            cfg.append("--host=" + triple)
        hint = {
            1: "or install the system package (Debian/Ubuntu: libsdl1.2-dev, MSYS2: mingw-w64-*-SDL, Homebrew: sdl12-compat)",
            2: "or install the system package (Debian/Ubuntu: libsdl2-dev, MSYS2: mingw-w64-*-SDL2, Homebrew: sdl2)",
            3: "or install the system package (Debian/Ubuntu: libsdl3-dev, MSYS2: mingw-w64-*-sdl3, Homebrew: sdl3)",
        }[ver]
        if not run_ok(cfg, cwd=build):
            die("SDL%d configure failed. %s" % (ver, hint))
        if not run_ok(["make", "-j%d" % ncpu()], cwd=build):
            die("SDL%d build failed. %s" % (ver, hint))
        if not run_ok(["make", "install"], cwd=build):
            die("SDL%d install failed. %s" % (ver, hint))
        if ver == 1:
            fix_sdl1_config(os.path.join(prefix, "bin", "sdl-config"))

    with open(stamp, "w") as f:
        f.write("ok\n")
    return prefix


def sdl_prefix_for(prefix, ver, host):
    """pkg-config dir + bin dir of an installed SDL prefix (both host and
    cross layouts are honoured: <prefix>/lib/<arch>-w64-mingw32 etc.)."""
    cand = []
    for sub in (
            os.path.join("lib", "pkgconfig"),
            os.path.join("lib", "x86_64-w64-mingw32", "pkgconfig"),
            os.path.join("lib", "i686-w64-mingw32", "pkgconfig"),
            os.path.join("lib", "x86_64-w64-mingw32ucrt", "pkgconfig"),
            os.path.join("lib", "aarch64-w64-mingw32", "pkgconfig"),
            os.path.join("mingw", "lib", "pkgconfig"),
            os.path.join("mingw64", "lib", "pkgconfig"),
    ):
        d = os.path.join(prefix, sub)
        if os.path.isdir(d):
            cand.append(d)
    bins = []
    for sub in ("bin", os.path.join("mingw", "bin"), os.path.join("mingw64", "bin")):
        d = os.path.join(prefix, sub)
        if os.path.isdir(d):
            bins.append(d)
    return cand, bins


# -----------------------------------------------------------------------------
# platforms
# -----------------------------------------------------------------------------

class Variant:
    def __init__(self, vid, desc, cc, sdl, args="", ext="elf", fb=False,
                 requires=(), skip_hint="", native=False, link_check=False,
                 force_local_sdl=False, unavailable=""):
        self.id = vid
        self.desc = desc
        self.cc = cc                # list of compiler args (may be resolved)
        self.sdl = sdl              # 1|2|3 (pinned, mirrors the CI matrix)
        self.args = args            # extra make variables, e.g. "FB=1"
        self.ext = ext              # exe | elf
        self.fb = fb
        self.requires = tuple(requires)
        self.skip_hint = skip_hint
        self.native = native        # can be RUN on this family of host
        self.link_check = link_check
        self.force_local_sdl = force_local_sdl  # always compile SDL into local/
        self.unavailable = unavailable  # host cannot build it at all
        self.skip = None            # set by the engine when not buildable
        self.sdl_mode = None        # system | local
        self.sdl_prefix = None
        self.sdl_pc = []
        self.sdl_bin = []

    def cc_string(self):
        return " ".join(self.cc)


def pick_host_variant(plat, host):
    """The variant `make <plat> run` executes: the newest SDL of the
    platform's variants that are runnable on this host."""
    best = None
    for v in plat.variants:
        if not v.native or v.skip:
            continue
        if best is None or v.sdl > best.sdl:
            best = v
    return best


class Platform:
    def __init__(self, name, zip_tag, variants, hosts=(), zip_readme=""):
        self.name = name
        self.zip_tag = zip_tag
        self.variants = variants
        self.hosts = hosts          # allowed Host.family values
        self.zip_readme = zip_readme

    def variant(self, vid):
        for v in self.variants:
            if v.id == vid:
                return v
        return None


def fix_sdl1_config(path):
    """Point a local sdl-config's --cflags at the OUTER include dir.

    SDL's generated wrapper emits -I<prefix>/include/SDL (the inner dir),
    which suits #include <SDL.h>. This codebase includes <SDL/SDL.h> - the
    same shape distro packages expose through /usr/include - so a bare
    -I<prefix>/include is what the header search actually needs.
    """
    if not os.path.isfile(path):
        return
    txt = open(path).read()
    open(path, "w").write(txt.replace("-I${prefix}/include/SDL",
                                      "-I${prefix}/include"))


def read_version():
    """MAJOR.MINOR.PATCH from source/version.h (the same values the Makefiles
    use for the zip names)."""
    vals = {}
    try:
        with open(os.path.join(ROOT, "source", "version.h")) as f:
            for line in f:
                m = re.match(r"#define (MAJOR|MINOR|PATCH)\s+(\d+)", line)
                if m:
                    vals[m.group(1)] = m.group(2)
    except OSError:
        pass
    return ".".join(vals.get(k, "0") for k in ("MAJOR", "MINOR", "PATCH"))


def write_build_info(plat, variants, host):
    """Write BUILD_INFO.txt (and copy LICENSE) into each built variant dir so
    every per-target release zip is self-contained."""
    d = os.path.join(DIST, plat.name)
    os.makedirs(d, exist_ok=True)
    try:
        uname = subprocess.run(["uname", "-srm"], stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL).stdout.decode().strip()
    except OSError:
        uname = ""
    stamp = time.strftime("%Y-%m-%d %H:%M:%S UTC", time.gmtime())
    ver = read_version()
    lic = os.path.join(ROOT, "LICENSE")
    lines = [
        "Minicraft %s -- %s platform build" % (ver, plat.name),
        "",
        "built on : %s  (%s%s)" % (stamp, host.describe(), ", " + uname if uname else ""),
        "",
        "contents :",
    ]
    for v in variants:
        if v.skip:
            lines.append("  %-14s SKIPPED  (%s)" % (v.id, v.skip_hint or v.skip))
        else:
            sdl_desc = ("local SDL%d" % v.sdl) if v.sdl_mode == "local" else ("system SDL%d" % v.sdl)
            lines.append("  %-14s %s  [cc: %s]" % (v.id, sdl_desc, v.cc_string()))
            vdir = os.path.join(d, v.id)
            os.makedirs(vdir, exist_ok=True)
            if os.path.isfile(lic):
                shutil.copy2(lic, os.path.join(vdir, "LICENSE"))
            with open(os.path.join(vdir, "BUILD_INFO.txt"), "w") as vf:
                vf.write(
                    "Minicraft %s -- %s (%s)\n"
                    "built on : %s (%s%s)\n"
                    "sdl      : %s\n"
                    "cc       : %s\n"
                    % (ver, v.id, v.desc, stamp, host.describe(),
                       ", " + uname if uname else "", sdl_desc, v.cc_string())
                )
    with open(os.path.join(d, "BUILD_INFO.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")


# -----------------------------------------------------------------------------
# engine
# -----------------------------------------------------------------------------

def check_toolchain(host, need, hint):
    """`need` is a list of (check, label) where check is a command list or
    None (label only). Returns False (and explains) when something is missing."""
    ok = True
    for check, label in need:
        if check is None:
            continue
        if not run_ok(check):
            warn("missing: %s" % label)
            ok = False
    if not ok:
        die(hint)
    return True


def multilib_ok(cc_args):
    """Can `cc_args` build a 32-bit Linux object (i386 target libs present)?"""
    if not has("sh"):
        return False
    return run_ok(["sh", "-c",
                   "printf 'int main(void){return 0;}\\n' | %s -m32 -x c - -o /dev/null >/dev/null 2>&1"
                   % " ".join(cc_args)])


# -----------------------------------------------------------------------------
# shell paths
# -----------------------------------------------------------------------------
# Everything written into local/env-<plat>.mk ends up on a shell command line
# (PATH, PKG_CONFIG_PATH, PKG_CONFIG_LIBDIR), and on MSYS2 the shell is an MSYS
# program while this Python is a native Windows one: sys.executable lives in
# C:/msys64/mingw64, so os.path.join() produces C:\Users\... and os.pathsep is
# ';'. Both are wrong for an MSYS sh, and a PATH holding "C:\a;C:\b" has no
# valid entry at all - which is how "make run" used to die with "make: command
# not found" on a machine where make worked perfectly. These two helpers keep
# the values in the form the recipes' shell actually parses.

def shell_path(path, host):
    """One path in the form the make recipes' shell understands."""
    if not path or host is None or host.family != "msys2":
        return path
    q = path.replace("\\", "/")
    m = re.match(r"^([A-Za-z]):/(.*)$", q)
    if m:
        # /c/Users/... - what `cygpath -u` prints on a stock MSYS2 install,
        # whose mount table maps each drive letter to /<letter>.
        return "/" + m.group(1).lower() + "/" + m.group(2)
    return q


def shell_path_list(paths, host):
    """A PATH / PKG_CONFIG_PATH style list for the recipes (':' separated)."""
    if not paths:
        return ""
    sep = ":" if (host is not None and host.family == "msys2") else os.pathsep
    return sep.join(shell_path(p, host) for p in paths)


def write_env_mk(plat, variants, extra_pc, extra_bin, host_variant="", host=None):
    os.makedirs(LOCAL, exist_ok=True)
    path = os.path.join(LOCAL, "env-%s.mk" % plat.name)
    with open(path, "w") as f:
        f.write("# Generated by config/%s/build.py -- do not edit.\n" % plat.name)
        f.write("PLAT := %s\n" % plat.name)
        f.write("VARIANTS := %s\n" % " ".join(v.id for v in variants))
        f.write("HOST_VARIANT := %s\n" % host_variant)
        pc = shell_path_list(extra_pc, host)
        f.write("SDL_PKG_CONFIG_PATH := %s\n" % pc)
        f.write("SDL_PATH_EXTRA := %s\n" % shell_path_list(extra_bin, host))
        for v in variants:
            f.write("V_%s_CC := %s\n" % (v.id, v.cc_string()))
            f.write("V_%s_SDL := %d\n" % (v.id, v.sdl))
            f.write("V_%s_ARGS := %s\n" % (v.id, v.args))
            f.write("V_%s_EXT := %s\n" % (v.id, v.ext))
            f.write("V_%s_SKIP := %s\n" % (v.id, "1" if v.skip else ""))
            f.write("V_%s_SKIP_HINT := %s\n" % (v.id, (v.skip or "").replace("$", "$$")))
            f.write("V_%s_PC := %s\n" % (v.id, shell_path_list(v.sdl_pc, host)))
            f.write("V_%s_BIN := %s\n" % (v.id, shell_path_list(v.sdl_bin, host)))
            f.write("V_%s_LOCAL_ONLY := %s\n" % (v.id, "1" if v.force_local_sdl else ""))
            if v.sdl_mode == "local" and v.sdl_prefix:
                f.write("V_%s_NOTE := local SDL%d\n" % (v.id, v.sdl))
            else:
                f.write("V_%s_NOTE := system SDL%d\n" % (v.id, v.sdl))
    info("wrote " + os.path.relpath(path, ROOT))
    return path


def engine_main(plat, argv):
    ap = argparse.ArgumentParser(description="minicraft %s build" % plat.name)
    ap.add_argument("--run", action="store_true",
                    help="run the built game afterwards (QEMU for bare)")
    ap.add_argument("--variants", metavar="LIST",
                    help="comma separated subset of variants to build")
    ap.add_argument("--no-zip", action="store_true", help="skip the release zip")
    ap.add_argument("--keep-local", action="store_true",
                    help="do not delete local/ when done")
    ap.add_argument("--rebuild-sdl", action="store_true",
                    help="force a fresh local SDL build even when stamped")
    args = ap.parse_args(argv)

    host = Host.detect()
    info("host: " + host.describe())
    if plat.hosts and host.family not in plat.hosts:
        die("platform '%s' is built from: %s (this host is %s).\n"
            "      Use a machine of one of those families, or the CI."
            % (plat.name, ", ".join(plat.hosts), host.family))

    mk = gnu_make(host)
    if not mk:
        if host.family in ("freebsd", "openbsd", "netbsd"):
            die("gmake not found in PATH (install GNU Make with your package manager).")
        die("make not found in PATH (install it with your package manager).")
    if not has("python3") and not has("python"):
        die("python3 not found in PATH (needed for asset packing and zips).")

    # -- optional feature checks -------------------------------------------
    multilib = None  # computed once, several 32-bit variants ask for it
    for v in plat.variants:
        if v.unavailable:
            v.skip = v.unavailable
        elif "multilib" in v.requires:
            if multilib is None:
                multilib = multilib_ok(["gcc"])
            if not multilib:
                v.skip = "no 32-bit (i386) toolchain/libraries on this host"

    # -- SDL per variant -----------------------------------------------------
    # Plain --run builds (and executes) just the host variant; combined with
    # --variants it honours the explicit list and runs the best one in it.
    host_variant = pick_host_variant(plat, host)
    if args.run and not args.variants:
        if host_variant is None:
            die("no runnable variant for this host (" + host.describe() + ")")
        want = {host_variant.id}
    elif args.variants:
        want = set(args.variants.split(","))
    else:
        want = None
    extra_pc, extra_bin = [], []
    for v in plat.variants:
        if want and v.id not in want:
            v.skip = v.skip or "not selected (--variants)"
            continue
        if v.skip:
            continue
        if args.rebuild_sdl and v.sdl:
            stamp = os.path.join(sdl_local_dir(host, v.id, v.sdl), ".build-complete")
            if os.path.exists(stamp):
                os.remove(stamp)
        if (not v.force_local_sdl) and (
                sdl_link_found(v.cc, v.sdl) if v.link_check else sdl_system_found(v.cc, v.sdl)):
            v.sdl_mode = "system"
        else:
            prefix = build_sdl_local(v.cc, v.sdl, v.id, host)
            v.sdl_mode = "local"
            v.sdl_prefix = prefix
            pc, bins = sdl_prefix_for(prefix, v.sdl, host)
            v.sdl_pc = list(pc)
            v.sdl_bin = list(bins)
            for d in pc:
                if d not in extra_pc:
                    extra_pc.append(d)
            for d in bins:
                if d not in extra_bin:
                    extra_bin.append(d)
        info("variant %-14s -> SDL%d (%s)" % (v.id, v.sdl, v.sdl_mode))

    if host_variant is not None:
        info("host variant for --run: " + host_variant.id)
    write_env_mk(plat, plat.variants, extra_pc, extra_bin,
                 host_variant.id if host_variant else "", host)
    write_build_info(plat, plat.variants, host)

    # -- build (the platform Makefile compiles + zips) -----------------------
    # Per-variant local SDL prefixes are wired individually in platform.mk
    # (V_<id>_PC / V_<id>_BIN) so multi-arch builds never mix pkg-config dirs.
    env = dict(os.environ)
    mkenv = ["NOZIP=1"] if args.no_zip else []
    if not run_ok([mk, "-C", os.path.join(ROOT, "config", plat.name)] + mkenv,
                  env=env):
        die("%s failed for platform %s" % (mk, plat.name))

    # -- run -----------------------------------------------------------------
    if args.run:
        if not run_ok([mk, "-C", os.path.join(ROOT, "config", plat.name), "run"],
                      env=env):
            die("run failed")

    # -- cleanup ---------------------------------------------------------------
    if args.keep_local:
        info("keeping local/ (use --keep-local next time to reuse it)")
    else:
        info("cleaning local/ ...")
        shutil.rmtree(LOCAL, ignore_errors=True)

    info("done. artifacts in dist/")


if __name__ == "__main__":
    die("config/engine.py is a library; run a platform script: "
        "config/<platform>/build.py  (or config/build.py --run)")
