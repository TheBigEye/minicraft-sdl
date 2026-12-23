# config/ -- per-platform build orchestration

Each platform lives in its own folder, wired to the top-level Makefile:

```
make            classic single-variant build (this machine, scripts/minicraft.mk)
make run        build for THIS machine (provisioning what is missing) and run
make linux      every Linux target     -> dist/minicraft_<v>_linux-*.zip
make win        every Windows target   -> dist/minicraft_<v>_win-*.zip
make mac        every macOS target     -> dist/minicraft_<v>_mac-*.zip
make freebsd    FreeBSD host target    -> dist/minicraft_<v>_freebsd-*.zip
make openbsd    OpenBSD host target    -> dist/minicraft_<v>_openbsd-*.zip
make netbsd     NetBSD host target     -> dist/minicraft_<v>_netbsd-*.zip
make bare       bootable Linux ISO     -> dist/minicraft_<v>_iso-any.zip
make r36s       R36S PortMaster port   -> dist/minicraft_<v>_r36s-arm64.zip
make clean      wipe build/ dist/ local/ and stray objects
```

Engine options pass through in `EXTRA`:

```
make linux EXTRA=--variants=linux-x64
make bare  EXTRA=--run --keep-local
```

## How a build flows

1. **`config/<platform>/build.py`** (thin, one per platform) names its
   variants, the same set as the release matrix, and hands off to
   **`config/engine.py`** (shared, standard library only, so it runs on a
   bare MSYS2 or macOS python too).
2. The engine **checks the host**: family/arch, make, the platform's
   toolchain (MSYS2 shell or mingw-w64 cross compilers, gcc/-m32 multilib,
   Apple clang...), and per-variant features. What the host cannot build is
   skipped with the exact missing piece named.
3. **SDL is resolved per variant**: system install first; otherwise the
   source pinned by the local engine (SDL 1.2.15, SDL2 2.32.10, SDL3 3.4.22;
   CI and dedicated platform scripts have separate pins) is downloaded into
   **`local/`**, built for that variant's compiler
   (`--host` taken from the compiler itself, so cross builds are correct;
   CMake for SDL3 is fetched the same way when missing) and stamped.
4. Everything resolved is written to **`local/env-<platform>.mk`** and the
   platform **`Makefile`** compiles the variants through the root engine
   (`scripts/minicraft.mk`), each with its own object tree
   (`build/<platform>/<variant>/`) and binary (`dist/<platform>/<variant>/`).
5. `config/mkzip.py` packs each built `dist/<platform>/<variant>/` (binary +
   `LICENSE` + `BUILD_INFO.txt`) into **`dist/minicraft_<v>_<variant>.zip`**.
6. **`local/` is deleted** afterwards, so the tree ends up exactly as
   clean as it started (`--keep-local` keeps the SDL builds for the next
   run).

## Files

| file                  | role                                             |
|-----------------------|--------------------------------------------------|
| `engine.py`           | shared engine: host check, local/ provisioning, env mk, handoff, cleanup |
| `build.py`            | `make run` dispatcher (picks the platform from the host) |
| `platform.mk`         | skeleton shared by the platform Makefiles        |
| `mkzip.py`            | deterministic stdlib zipping                     |
| `r36s/`               | R36S PortMaster port: cross build with zig, own packaging ([README](r36s/README.md)) |
| `win/ linux/ mac/ freebsd/ openbsd/ netbsd/ bare/` | one folder per platform: `build.py` + `Makefile` + `README.md` |

## Haiku, SerenityOS, RISC OS and FreeDOS

`make haiku`, `make serenity`, `make riscos` and `make freedos` use the same per-platform
build scripts as the release and snapshot jobs. Targets and host constraints:

| Target | Build host | Details |
|---|---|---|
| `haiku-x64` | Native Haiku x86-64 | [Haiku](haiku/README.md) |
| `haiku-x86` | Linux x86-64 + Docker | [Haiku hybrid](haiku/README.md) |
| `serenity-x64` | Linux x86-64 + Docker or prepared matching Serenity SDK | [SerenityOS](serenity/README.md) |
| `riscos-arm32` | Linux x86-64 | [RISC OS](riscos/README.md) |
| `freedos-x86` | Linux x86-64 | [FreeDOS](freedos/README.md) |

Use `EXTRA=--no-zip` to stage only the payload, or select explicitly with
`EXTRA=--variants=haiku-x86`. The cold SerenityOS SDK build takes much longer
than the game build. Both CI workflows share the SDK image cache.
