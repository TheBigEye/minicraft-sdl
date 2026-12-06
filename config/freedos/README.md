# Minicraft on FreeDOS (x86)

Extract the ZIP and run `MINICRFT.EXE`. It is a native 32-bit DJGPP executable with SDL3 linked statically and audio disabled. The software video backend needs VGA/VESA; use VBE with a 640×480 or larger mode. Keep the included, unmodified `CWSDPMI.EXE` beside the game unless your DOS environment already supplies a compatible 32-bit DPMI host.

Build from Linux x86-64 with `make freedos`. Requires Curl, CMake, GNU Make, pkg-config, binutils, Python 3, `file`, `unzip` and `libfl2` (Debian/Ubuntu). The build downloads pinned DJGPP and SDL3 sources. FreeDOS uses SDL3 rather than SDL 1.2 because SDL3 has the upstream native DJGPP video/input backend.

## CWSDPMI notice

The included CWSDPMI r7 binary is © 1995–2010 Charles W. Sandmann and is redistributed unmodified with `CWSDPMI.TXT`. You have the right to obtain its [source code](https://www.delorie.com/pub/djgpp/current/v2misc/csdpmi7s.zip) and [binary updates](https://www.delorie.com/pub/djgpp/current/v2misc/).
