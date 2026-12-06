# Minicraft on RISC OS (ARM32)

GCCSDK ARM32 build for modern ARM hardware running RISC OS 5. Uses SDL3's native software video driver and plots directly to the screen; it is not a Wimp windowed app. If audio is unavailable, Minicraft continues silently; the SDL audio backend needs DigitalRenderer.

The binary has RISC OS ELF filetype `&E1F`. Unpack with a RISC OS-aware tool, or restore the type from a TaskWindow with `SetType minicraft E1F` if the archive tool does not do so.

Local build: `make riscos` on Linux x86-64. Requires Curl, CMake, GNU Make, pkg-config, binutils and Python 3. The build downloads pinned GCCSDK and SDL3 sources.
