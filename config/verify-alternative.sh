#!/usr/bin/env bash
# Host-side checks for binaries that cannot run on the Linux CI runner.
set -euo pipefail
case "${1:-}" in
    haiku-x64|haiku-x86) exe="dist/haiku/$1/minicraft" ;;
    riscos-arm32) exe=dist/riscos/riscos-arm32/minicraft,e1f ;;
    serenity-x64) exe=dist/serenity/serenity-x64/minicraft ;;
    freedos-x86)
        # Native DOS MZ stub wrapping an i386 DJGPP COFF program, not PE.
        exe=dist/freedos/freedos-x86/MINICRFT.EXE
        test -x "$exe"
        test -s "${exe%/*}/CWSDPMI.EXE"
        test -s "${exe%/*}/CWSDPMI.TXT"
        test ! -e "${exe%.*}.exe"
        # Check bytes instead of depending on wording from the host's libmagic.
        python3 - "$exe" <<'PYTHON_DOS'
import struct
import sys
from pathlib import Path

p = Path(sys.argv[1])
b = p.read_bytes()

def fail(reason):
    raise SystemExit(f"{p}: {reason}")

if len(b) < 64 or b[:2] != b"MZ":
    fail("missing DOS MZ header")
last, pages = struct.unpack_from("<HH", b, 2)
header = struct.unpack_from("<H", b, 8)[0] * 16
coff = pages * 512 if last == 0 else (pages - 1) * 512 + last
if not (pages and last < 512 and 28 <= header < coff <= len(b) - 20):
    fail("invalid DOS stub size or missing COFF payload")
if b[header:header + 8] != b"go32stub":
    fail("missing DJGPP go32 stub")
machine, sections, _, _, _, optsize, flags = struct.unpack_from("<HHIIIHH", b, coff)
if machine != 0x014C or not sections or not (flags & 0x0002):
    fail("payload is not a 32-bit i386 COFF executable")
if coff + 20 + optsize + 40 * sections > len(b):
    fail("truncated COFF section table")
print(f"{p}: DOS MZ / DJGPP go32 stub / i386 COFF")
PYTHON_DOS
        exit 0
        ;;
    *) echo "Unknown alternative target: ${1:-}" >&2; exit 1 ;;
esac
test -x "$exe"
header=$(readelf -h "$exe")
libs=$(readelf -d "$exe")
case "$1" in
    haiku-x64)
        grep -E 'Class: +ELF64$' <<< "$header"
        grep -E 'Machine: +Advanced Micro Devices X86-64$' <<< "$header"
        grep -F 'Shared library: [libroot.so]' <<< "$libs"
        grep -E 'Shared library: \[libSDL3\.so' <<< "$libs"
        ;;
    haiku-x86)
        grep -E 'Class: +ELF32$' <<< "$header"
        grep -E 'Machine: +Intel 80386$' <<< "$header"
        grep -F 'Shared library: [libroot.so]' <<< "$libs"
        ! grep -q 'libSDL3\.so' <<< "$libs" || exit 1
        ;;
    riscos-arm32)
        grep -E 'Class: +ELF32$' <<< "$header"
        grep -E 'Machine: +ARM$' <<< "$header"
        grep -F 'Version5 EABI' <<< "$header"
        ! grep -q '(NEEDED)' <<< "$libs" || exit 1
        ;;
    serenity-x64)
        grep -E 'Class: +ELF64$' <<< "$header"
        grep -E 'Machine: +Advanced Micro Devices X86-64$' <<< "$header"
        segments=$(readelf -l "$exe")
        grep -F '/usr/lib/Loader.so' <<< "$segments"
        grep -E 'Shared library: \[libSDL2' <<< "$libs"
        ;;
esac
