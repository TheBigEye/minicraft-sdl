#!/usr/bin/env python3
# =============================================================================
# config/r36s/package.py -- stage the PortMaster port and zip it
#
#   package.py --binary <minicraft.aarch64> --glibc <X.Y> [--no-zip]
#
# The zip is laid out to be unpacked straight into the console's ports folder,
# and is also a valid PortMaster "autoinstall" zip:
#
#   Minicraft.sh
#   README.txt
#   minicraft/...
#
# Standard library only.
# =============================================================================

import argparse
import os
import re
import shutil
import struct
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from engine import die, info, read_version, ROOT, DIST  # noqa: E402

TEMPLATES = os.path.join(HERE, "port")
STAGE = os.path.join(DIST, "r36s", "package")
EXECUTABLES = ("Minicraft.sh", "minicraft/minicraft.aarch64")


def check_binary(path, glibc):
    """Fails the build if the binary could not start on the console."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:5] != b"\x7fELF\x02" or struct.unpack_from("<H", data, 18)[0] != 183:
        die("not a 64-bit ARM (AArch64) ELF: " + path)

    def key(version):
        return tuple(int(x) for x in version.split("."))

    needed = sorted({v.decode() for v in
                     re.findall(rb"GLIBC_(\d+(?:\.\d+)+)", data)}, key=key)
    if not needed or key(needed[-1]) > key(glibc):
        die("the binary needs GLIBC_%s, more than the %s target"
            % (needed[-1] if needed else "?", glibc))
    if b"libSDL2-2.0.so.0" not in data:
        die("the binary is not linked against the console's libSDL2-2.0.so.0")
    info("binary OK: AArch64, needs GLIBC_%s or newer, system SDL2" % needed[-1])


def put_text(name, version, newline="\n"):
    """Copies a template with fixed line endings: a CRLF checkout would break
    the launch script on the console."""
    with open(os.path.join(TEMPLATES, name), encoding="utf-8") as f:
        text = f.read().replace("@VERSION@", version)
    with open(os.path.join(STAGE, name), "w", encoding="utf-8",
              newline=newline) as f:
        f.write(text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", required=True)
    ap.add_argument("--glibc", required=True)
    ap.add_argument("--no-zip", action="store_true")
    args = ap.parse_args()

    check_binary(args.binary, args.glibc)
    version = read_version()

    shutil.rmtree(STAGE, ignore_errors=True)
    os.makedirs(os.path.join(STAGE, "minicraft", "licenses"))

    put_text("Minicraft.sh", version)
    put_text("README.txt", version, newline="\r\n")
    for name in ("minicraft.gptk", "port.json", "README.md", "gameinfo.xml"):
        put_text("minicraft/" + name, version)
    shutil.copyfile(os.path.join(TEMPLATES, "minicraft", "screenshot.png"),
                    os.path.join(STAGE, "minicraft", "screenshot.png"))
    shutil.copyfile(os.path.join(ROOT, "LICENSE"),
                    os.path.join(STAGE, "minicraft", "licenses", "LICENSE"))
    shutil.copyfile(args.binary,
                    os.path.join(STAGE, "minicraft", "minicraft.aarch64"))
    for name in EXECUTABLES:
        os.chmod(os.path.join(STAGE, name), 0o755)

    if args.no_zip:
        info("staged -> " + os.path.relpath(STAGE, ROOT))
        return 0

    zpath = os.path.join(DIST, "minicraft_%s_r36s-arm64.zip" % version)
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for base, dirs, files in os.walk(STAGE):
            dirs.sort()
            for name in sorted(files):
                full = os.path.join(base, name)
                rel = os.path.relpath(full, STAGE).replace(os.sep, "/")
                entry = zipfile.ZipInfo(rel)  # fixed date: reproducible zip
                entry.create_system = 3       # Unix, so the modes are honoured
                entry.compress_type = zipfile.ZIP_DEFLATED
                mode = 0o755 if rel in EXECUTABLES else 0o644
                entry.external_attr = (0o100000 | mode) << 16
                with open(full, "rb") as f:
                    z.writestr(entry, f.read())
    info("zipped -> " + os.path.relpath(zpath, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
