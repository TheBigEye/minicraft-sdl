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
        LC_ALL=C file "$exe" | grep -E 'MS-DOS executable, COFF for MS-DOS, DJGPP go32'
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
