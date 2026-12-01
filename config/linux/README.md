# Linux build config

Builds every Linux variant of the release matrix (all with `FB=1`, the
framebuffer/KMSDRM driver, so the same binary runs on bare metal and in CI):

| variant    | compiler | SDL     | needs            |
|------------|----------|---------|------------------|
| `glibc-sdl3` | `gcc`  | SDL3    | —                |
| `glibc-sdl2` | `gcc`  | SDL2    | —                |
| `glibc-sdl1` | `gcc`  | SDL 1.2 | —                |
| `i686-sdl3`  | `gcc -m32` | SDL3 | 32-bit toolchain (`gcc-multilib`) |
| `i686-sdl2`  | `gcc -m32` | SDL2 | 32-bit toolchain (`gcc-multilib`) |
| `i686-sdl1`  | `gcc -m32` | SDL 1.2 | 32-bit toolchain (`gcc-multilib`) |

## Usage

```
make linux                    # everything (top level)
python3 config/linux/build.py             # same, from here
python3 config/linux/build.py --variants=glibc-sdl2
python3 config/linux/build.py --run       # build the host variant and play
```

The script checks the host first (make, gcc, SDL). Whatever is missing gets
downloaded into `local/` (SDL source, built with the right compiler) and is
deleted again after the build (`--keep-local` keeps it for the next run).

Output:

```
dist/linux/<variant>/minicraft          the binaries
dist/minicraft_<v>_elf.zip              the release zip (top folder per variant)
```
