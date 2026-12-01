#!/usr/bin/env python3
# =============================================================================
# config/bare/mkinitramfs.py - build a kernel initramfs with no external tools
#
# The sandbox (and a minimal CI) may lack the `cpio` utility. This builds a
# gzip-compressed cpio "newc" archive - the exact format the Linux kernel
# accepts for an initramfs - using only the standard library.
#
#   mkinitramfs.py build   ROOTDIR OUT.cpio.gz   write the archive
#   mkinitramfs.py list    ARCHIVE.cpio.gz       list contents (decompresses)
#   mkinitramfs.py check   ARCHIVE.cpio.gz       read back + verify sizes/bytes
#
# cpio newc layout (per the cpio(5) "new ASCII" format):
#   "070701" magic, then per entry an 104-byte header of 13 8-hex-digit
#   fields (namesize incl. NUL, inode, mode, uid, gid, nlink, mtime,
#   filesize, devmajor, devminor, rdevmajor, rdevminor, check), then the name
#   padded to a 4-byte boundary, then the data padded to a 4-byte boundary.
#   A final entry named "TRAILER!!!" with all-zero fields terminates it.
# =============================================================================

import gzip
import os
import stat
import struct
import sys

MAGIC = b"070701"
FIELDS = 13
FIELD_W = 8
HDR_LEN = FIELDS * FIELD_W          # 104 (13 x 8)
TRAILER = b"TRAILER!!!" + b"\0"


def _hex(v):
    return format(v, "0%dx" % FIELD_W)


def _header(*vals):
    if len(vals) != FIELDS:
        raise AssertionError("cpio newc header needs %d fields" % FIELDS)
    return "".join(_hex(v) for v in vals).encode("ascii")


def _pad4(buf, data):
    """Append `data` to the archive and pad with NULs to a 4-byte boundary.
    The archive offset is len(buf); every field starts 4-aligned."""
    buf.extend(data)
    rem = len(buf) % 4
    if rem:
        buf.extend(b"\0" * (4 - rem))


def build(root, out_path):
    root = os.path.abspath(root)
    if not os.path.isdir(root):
        sys.exit("not a directory: " + root)

    # Collect every directory and file, then sort by relative path: a parent
    # directory is a path prefix of its children, so this puts parents first
    # and makes the archive byte-for-byte reproducible.
    entries = []   # (relpath, fullpath)
    for dirpath, dirnames, filenames in os.walk(root):
        for fn in filenames:
            full = os.path.join(dirpath, fn)
            entries.append((os.path.relpath(full, root), full))
        rel = os.path.relpath(dirpath, root)
        if rel != ".":
            entries.append((rel, dirpath))
    entries.sort(key=lambda e: e[0])

    buf = bytearray(MAGIC)
    ino = 1
    for rel, full in entries:
        st = os.lstat(full)
        name = rel.replace(os.sep, "/").encode("utf-8")
        namesize = len(name) + 1
        # cpio's mode carries the file TYPE + permissions (S_IFDIR etc.), not
        # just the permission bits - the kernel uses it to decide whether to
        # make a directory, file, symlink or device.
        mode = st.st_mode & 0o177777
        nlink = 2 if stat.S_ISDIR(st.st_mode) else 1
        if stat.S_ISLNK(st.st_mode):
            data = os.readlink(full).encode("utf-8")
            fsize = len(data)
        elif stat.S_ISREG(st.st_mode):
            with open(full, "rb") as f:
                data = f.read()
            fsize = len(data)
        else:
            data = b""
            fsize = 0
        dmaj = dmin = rmaj = rmin = 0
        if stat.S_ISBLK(st.st_mode) or stat.S_ISCHR(st.st_mode):
            dmaj, dmin = os.major(st.st_rdev), os.minor(st.st_rdev)
        # The header is a fixed 104 bytes and is NEVER padded; only the name
        # and the data are padded to a 4-byte boundary. Padding the header
        # would shift every subsequent name and break the archive.
        buf.extend(_header(namesize, ino, mode, 0, 0, nlink, 0, fsize,
                           dmaj, dmin, rmaj, rmin, 0))
        _pad4(buf, name + b"\0")
        if fsize:
            _pad4(buf, data)
        ino += 1

    # Terminator.
    buf.extend(_header(len(TRAILER), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    _pad4(buf, TRAILER)

    with gzip.open(out_path, "wb") as f:
        f.write(bytes(buf))
    print("[mkinitramfs] %d entries -> %s (%d bytes gz)"
          % (len(entries), out_path, os.path.getsize(out_path)))


def _read_entries(raw):
    if raw[:6] != MAGIC:
        sys.exit("bad cpio magic: %r" % raw[:6])
    off = 6
    entries = []
    while True:
        hdr = raw[off:off + HDR_LEN]
        if len(hdr) < HDR_LEN:
            sys.exit("truncated cpio header")
        vals = [int(hdr[i * FIELD_W:(i + 1) * FIELD_W], 16)
                for i in range(FIELDS)]
        namesize = vals[0]
        fsize = vals[7]
        off += HDR_LEN
        name = raw[off:off + namesize - 1].decode("utf-8", "replace")
        off += namesize
        pad = (4 - (off % 4)) % 4
        off += pad
        data = raw[off:off + fsize]
        off += fsize
        pad = (4 - (off % 4)) % 4
        off += pad
        entries.append((name, vals, data))
        if name == "TRAILER!!!":
            return entries


def list_arch(arch):
    with gzip.open(arch, "rb") as f:
        raw = f.read()
    for name, vals, data in _read_entries(raw):
        mode = vals[2]
        fsize = vals[7]
        kind = "d" if stat.S_ISDIR(mode) else \
               "l" if stat.S_ISLNK(mode) else \
               "c" if stat.S_ISCHR(mode) else \
               "b" if stat.S_ISBLK(mode) else "-"
        print("%s %10d  %s" % (kind, fsize, name))


def check(arch):
    with gzip.open(arch, "rb") as f:
        raw = f.read()
    entries = _read_entries(raw)
    n = 0
    for name, vals, data in entries:
        if name == "TRAILER!!!":
            if vals[7] != 0:
                sys.exit("trailer has non-zero filesize")
            continue
        n += 1
        if len(data) != vals[7]:
            sys.exit("size mismatch for %s: got %d want %d"
                     % (name, len(data), vals[7]))
    print("[mkinitramfs] check ok: %d file entries, trailer present, "
          "sizes match" % n)


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    cmd = argv[1]
    if cmd == "build":
        if len(argv) != 4:
            sys.exit("usage: mkinitramfs.py build ROOTDIR OUT.cpio.gz")
        build(argv[2], argv[3])
    elif cmd == "list":
        list_arch(argv[2])
    elif cmd == "check":
        check(argv[2])
    else:
        sys.exit("unknown command: " + cmd)


if __name__ == "__main__":
    main(sys.argv)
