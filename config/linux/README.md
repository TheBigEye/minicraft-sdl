# Linux build config

Builds the Linux SDL3 targets of the release matrix (all with `FB=1`, the
framebuffer/KMSDRM driver, so the same binary runs on bare metal and in CI):

| variant     | compiler   | SDL  | needs            |
|-------------|------------|------|------------------|
| `linux-x64` | `gcc`      | SDL3 | —                |
| `linux-x86` | `gcc -m32` | SDL3 | 32-bit toolchain (`gcc-multilib`) |

## Usage

```sh
make linux                                # build every buildable target + zips
python3 config/linux/build.py             # same, directly
python3 config/linux/build.py --variants=linux-x64
python3 config/linux/build.py --run       # build the host target and play
```

The script checks the host first (make, gcc, SDL3). Whatever is missing gets
downloaded into `local/` (SDL3 source, built with the right compiler) and is
deleted again after the build (`--keep-local` keeps it for the next run).

Output:

```
dist/linux/linux-x64/minicraft
dist/linux/linux-x86/minicraft
dist/minicraft_<v>_linux-x64.zip
dist/minicraft_<v>_linux-x86.zip
```
