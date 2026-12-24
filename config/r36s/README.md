# R36S (ArkOS / dArkOS)

A PortMaster port for the R36S: AArch64, SDL2, 640x480.

```bash
make r36s                       # -> dist/minicraft_<v>_r36s-arm64.zip
make r36s EXTRA=--keep-local    # keep the toolchain for the next build
make r36s EXTRA=--no-zip        # only stage dist/r36s/package/
```

Builds on Linux or macOS (on Windows, use WSL) and needs only `python3` and
`make`. No root, Docker or cross toolchain has to be installed.

## Installing on the console

Unpack the zip into the `ports` folder of the game card (`EASYROMS/ports`, or
`roms2/ports` with two cards), so that you get `ports/Minicraft.sh` and
`ports/minicraft/`. PortMaster must be installed. `README.txt` in the zip says
the same step by step.

## How it works

| Problem | Solution |
|--|--|
| ArkOS has glibc 2.30, the CI runners 2.39 | `zig cc -target aarch64-linux-gnu.2.27`; `package.py` rejects a binary that needs more |
| The console's SDL2 is patched for its hardware | link against it dynamically; the SDL2 built here is never shipped |
| 864x576 window on a 640x480 screen | `-DDOS_VIEWPORT`, the renderer's existing letterboxing |
| No gamepad support in the game | `gptokeyb` with `port/minicraft/minicraft.gptk` |

The port needs no code of its own inside the game.

`USE_FB` is left off on purpose: SDL2 picks the video driver itself, which also
works on firmwares that do not use plain KMSDRM.

## Files

- `build.py`: fetches zig, builds the link-only SDL2, runs the Makefile.
- `Makefile`: compiles through `scripts/minicraft.mk` and calls `package.py`.
- `package.py`: checks the binary, stages the port and zips it.
- `port/`: launch script, key mapping, PortMaster metadata and instructions.
