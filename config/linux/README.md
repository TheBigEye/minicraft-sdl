# Linux build config

Builds the 5 Linux SDL3 targets of the release matrix (all with `FB=1` and
statically linked `libSDL3.a` compiled from source, so the same binary runs on
X11, Wayland and headless KMSDRM/framebuffer without requiring `libSDL3.so` on
the target machine):

| variant         | compiler                   | SDL         | needs (on x86_64 Debian/Ubuntu) |
|-----------------|----------------------------|-------------|---------------------------------|
| `linux-x64`     | `gcc`                      | static SDL3 | —                               |
| `linux-x86`     | `gcc -m32`                 | static SDL3 | `gcc-multilib`                  |
| `linux-arm64`   | `aarch64-linux-gnu-gcc`    | static SDL3 | `gcc-aarch64-linux-gnu`         |
| `linux-armv7`   | `arm-linux-gnueabihf-gcc`  | static SDL3 | `gcc-arm-linux-gnueabihf`       |
| `linux-riscv64` | `riscv64-linux-gnu-gcc`    | static SDL3 | `gcc-riscv64-linux-gnu`         |

On native ARM64 / ARMv7 / RISC-V Linux hosts, the matching variant uses the
host's native `gcc` automatically.

## Usage

```sh
make linux                                # build every buildable target + zips
python3 config/linux/build.py             # same, directly
python3 config/linux/build.py --variants=linux-x64
python3 config/linux/build.py --run       # build the host target and play
```

The script checks the host first (`make`, compilers) and downloads + builds
static SDL3 (`release-3.4.22`) into `local/` for each selected target, then
deletes `local/` when done (`--keep-local` keeps the local SDL3 builds for the
next run).

Output:

```
dist/linux/linux-x64/minicraft
dist/linux/linux-x86/minicraft
dist/linux/linux-arm64/minicraft
dist/linux/linux-armv7/minicraft
dist/linux/linux-riscv64/minicraft
dist/minicraft_<v>_linux-x64.zip
dist/minicraft_<v>_linux-x86.zip
dist/minicraft_<v>_linux-arm64.zip
dist/minicraft_<v>_linux-armv7.zip
dist/minicraft_<v>_linux-riscv64.zip
```
