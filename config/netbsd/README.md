# NetBSD build config

Builds the NetBSD SDL3 target of the release matrix (`x86_64`):

| variant      | compiler | SDL  | packages |
|--------------|----------|------|----------|
| `netbsd-x64` | `cc`     | SDL3 | `pkg_add -uu gmake pkgconf SDL3` |

## Usage

On a NetBSD machine (with `/usr/pkg/bin` in `PATH` and `python3` installed for
the orchestrator):

```sh
gmake netbsd                              # build the host target + zip
python3 config/netbsd/build.py            # same, directly
python3 config/netbsd/build.py --run      # build and play
```

Or classic single-variant build directly with GNU Make (no Python needed):

```sh
gmake CC=cc SDL=3
```

In GitHub Actions, `netbsd-x64` is built inside a real NetBSD VM via
`vmactions/netbsd-vm@v1`.

Output:

```
dist/netbsd/netbsd-x64/minicraft
dist/minicraft_<v>_netbsd-x64.zip
```
