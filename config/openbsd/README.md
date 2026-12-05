# OpenBSD build config

Builds the OpenBSD SDL3 targets of the release matrix (`x86_64` and `aarch64`):

| variant         | compiler | SDL  | packages |
|-----------------|----------|------|----------|
| `openbsd-x64`   | `cc`     | SDL3 | `pkg_add gmake sdl3` |
| `openbsd-arm64` | `cc`     | SDL3 | `pkg_add gmake sdl3` |

## Usage

On an OpenBSD machine (with `python3` installed for the orchestrator):

```sh
gmake openbsd                              # build the host target + zip
python3 config/openbsd/build.py            # same, directly
python3 config/openbsd/build.py --run      # build and play
```

Or classic single-variant build directly with GNU Make (no Python needed):

```sh
gmake CC=cc SDL=3
```

In GitHub Actions, both `openbsd-x64` and `openbsd-arm64` are built inside
real OpenBSD VMs via `vmactions/openbsd-vm@v1`.

Output:

```
dist/openbsd/openbsd-x64/minicraft
dist/openbsd/openbsd-arm64/minicraft
dist/minicraft_<v>_openbsd-x64.zip
dist/minicraft_<v>_openbsd-arm64.zip
```
