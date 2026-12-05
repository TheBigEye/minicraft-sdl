# FreeBSD build config

Builds the FreeBSD SDL3 targets of the release matrix (`x86_64` and `aarch64`):

| variant         | compiler | SDL  | packages |
|-----------------|----------|------|----------|
| `freebsd-x64`   | `cc`     | SDL3 | `pkg install gmake pkgconf sdl3` |
| `freebsd-arm64` | `cc`     | SDL3 | `pkg install gmake pkgconf sdl3` |

## Usage

On a FreeBSD machine (with `python3` installed for the orchestrator):

```sh
gmake freebsd                              # build the host target + zip
python3 config/freebsd/build.py            # same, directly
python3 config/freebsd/build.py --run      # build and play
```

Or classic single-variant build directly with GNU Make (no Python needed):

```sh
gmake CC=cc SDL=3
```

In GitHub Actions, both `freebsd-x64` and `freebsd-arm64` are built inside
real FreeBSD VMs via `vmactions/freebsd-vm@v1`.

Output:

```
dist/freebsd/freebsd-x64/minicraft
dist/freebsd/freebsd-arm64/minicraft
dist/minicraft_<v>_freebsd-x64.zip
dist/minicraft_<v>_freebsd-arm64.zip
```
