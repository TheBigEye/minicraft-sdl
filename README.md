# Minicraft SDL

A C port of **Minicraft** - the game that Markus "Notch" Persson wrote in 48 hours for
*Ludum Dare 22* (December 2011) now built on C and SDL.

The port keeps the original Java game's logic, classes and file organization as
close as possible (reference: [skeeto/Minicraft](https://github.com/skeeto/Minicraft))
while being fully playable and **completable**: gather resources, craft tools,
farm, fight monsters, dig down to the deepest caves, and climb to the sky
island to defeat the **Air Wizard**.

---

### Requirements

The build needs **one** of SDL 1.2, SDL2 or SDL3. Which one is picked is described under [Build options](#build-options); anything installed will do.

| Platform | Packages |
|---|---|
| Debian/Ubuntu | `build-essential`, `libsdl3-dev` (or `libsdl2-dev`, or `libsdl1.2-dev`). Note `libsdl3-dev` only exists from Ubuntu 25.10 onwards. |
| Fedora | `gcc`, `make`, `SDL3-devel` |
| macOS (Homebrew) | Xcode command line tools (Apple clang, `make`), then `brew install pkgconf sdl3`. Homebrew does not package SDL 1.2, so SDL3 is the supported flavor on macOS. |
| Windows x64 (MSYS2 MINGW64) | `mingw-w64-x86_64-gcc`, `mingw-w64-x86_64-make`, `mingw-w64-x86_64-sdl3` (or `mingw-w64-x86_64-SDL2`, or `mingw-w64-x86_64-SDL`) |
| Windows x86 (MSYS2 MINGW32) | `mingw-w64-i686-gcc`, `mingw-w64-i686-make`, `mingw-w64-i686-SDL2` (or `mingw-w64-i686-SDL`). MSYS2 has **no** 32-bit SDL3, so SDL3 on i686 Windows means building SDL3 from source. |
| Embedded / cross | any GCC cross toolchain via `CC=...`; add `NO_AUDIO=1` / `FB=1` as needed |

`python3` is **optional**: it is only needed to re-pack assets when you modify them the generated C arrays are committed to the repo.

### Build & run

There are two ways to build, both documented in full under [Build options](#build-options) and [`config/README.md`](config/README.md).

**Build the game** for this machine (classic single-variant build,
`scripts/minicraft.mk`):

```sh
make          # build the game (auto-detects SDL 3 -> 2 -> 1)
```

**Build for this machine and run**, the `config/` orchestrator picks the
platform from the host and provisions anything missing into `local/`:

```sh
make run
```

**Per-platform release builds** (`config/` orchestration): each target builds
*every* variant for that platform and packs the release zip. The orchestrator
(`config/<platform>/build.py`) checks the host, **downloads anything missing
(SDL, Limine, the kernel, CMake, ...) into `local/`, then deletes it again**,
so a bare machine with just a compiler can still produce the release:

```sh
make linux    # every Linux variant     -> dist/minicraft_<v>_elf.zip
make win      # every Windows variant   -> dist/minicraft_<v>_exe.zip
make mac      # every macOS variant     -> dist/minicraft_<v>_app.zip
make bare     # bootable Linux ISO      -> dist/minicraft_<v>_iso.zip
```

On Windows (MSYS2 shell): `mingw32-make` (or `make`) produces `game.exe`.

On macOS: `make CC=cc SDL=3` builds `game` with Apple clang. Use `CC=cc`
because a bare `gcc` binary is not guaranteed to exist; SDL3 is selected on
purpose because Homebrew has no SDL 1.2 package.

### Build options

| Command | Effect |
|---|---|
| `make` | Auto: uses the newest SDL installed. |
| `make SDL=3` | SDL3, pinned: fails with a clear message if it is not installed |
| `make SDL=2` | SDL2, pinned |
| `make SDL=1` | SDL 1.2, pinned |
| `make FB=1` | Prefer the Linux framebuffer: KMSDRM (SDL2/SDL3) or fbcon (SDL1) |
| `make NO_AUDIO=1` | Silent build - no audio code at all (embedded targets) |
| `make DEBUG=1` | Debug build (`-g -O0`), used by the VSCode F5 launcher |
| `CC=riscv64-linux-gnu-gcc make SDL=1 FB=1` | Cross-compilation example |

Options combine, e.g. `make SDL=1 NO_AUDIO=1 DEBUG=1`.

With no `SDL=` (or `SDL=auto`) the Makefile walks 3 -> 2 -> 1 and uses the
first one it finds; when none is installed it stops and tells you what to
install. Naming a version pins it: the build then uses that one or fails, it
never quietly substitutes a different library.

### Bare-metal (bootable multi-arch Linux ISO)

`make bare` (see [`config/bare/README.md`](config/bare/README.md)) produces
**`minicraft-<v>-linux.iso`**, a hybrid **Limine** ISO (CD + USB, **BIOS +
UEFI**, **i686 + x86_64**) that boots Minicraft directly as `/init` under a
minimal Linux kernel with no OS or window manager:

- Two minimal kernels (`vmlinuz-x86-64` and `vmlinuz-ia-32`) selected
  automatically by Limine according to the CPU architecture, with universal
  Linux `/dev/fb0` framebuffer video, PS/2 + USB input and ALSA audio.
- One shared initramfs containing a 32-bit static `/init` plus both statically
  linked game binaries (`minicraft-x86_64` and `minicraft-i686`); at boot
  `/init` inspects `uname().machine` and launches the matching architecture.

```sh
make bare       # ISO + dist/minicraft_<v>_iso.zip
make bare-run   # same, then boot the ISO in QEMU (BIOS=1 or ARCH=i686)
```

#### Why a bootable Minicraft?

Part of the fun, and a core goal of this project, is pushing portability as
far as it can go: trying to make **Minicraft run on practically any machine,
platform, or device imaginable**.

That is why the codebase supports three generations of SDL (1.2, 2, and 3),
32-bit and 64-bit targets, headless/no-audio and raw Linux framebuffer builds
for embedded or retro hardware, and even this standalone bootable ISO. If a
machine has a screen, a keyboard, and a way to boot a USB stick or CD, even
without an operating system installed, it should be able to play Minicraft.

### Make targets

| Target | Description |
|---|---|
| `make` / `make all` | Classic single-variant build of the `game` binary |
| `make run` | Build for this machine (provisioning what is missing) and run |
| `make linux` / `win` / `mac` | Every variant for that platform -> the release zip (self-provisioning) |
| `make bare` | Bootable multi-arch Linux ISO -> `dist/minicraft_<v>_iso.zip` |
| `make bare-run` | `make bare`, then boot the ISO in QEMU |
| `make clean` | Remove `build/`, `dist/`, `local/` and stray objects |
| `make assets` | Force re-packing of `assets/*.png`/`*.wav` into C arrays (needs `python3`) |
| `make vsconfig` | Generate `.vscode/` configuration for this machine |

Platform targets take engine options through `EXTRA`, e.g.
`make linux EXTRA=--variants=glibc-sdl2` or `make bare EXTRA=--run --keep-local`.

---

## Controls

| Action | Keys |
|---|---|
| Move | Arrow keys, or `W` `A` `S` + `6` for right (yes, `6`, a quirk of the original keymap, preserved) |
| Attack / use / place | `Space`, `C`, `Left Ctrl`, `Insert` |
| Menu / confirm / back | `Enter`, `X`, `Tab`, `Alt` |

The in-game menu also shows hints: *(ARROW KEYS, X AND C)*.


## Code layout

```
Makefile         thin top level: platform targets (linux/win/mac/bare) + classic build
config/          per-platform build orchestration (see config/README.md)
  engine.py        shared engine: host check, local/ provisioning, env, cleanup
  win/ linux/ mac/ bare/   one folder per platform: build.py + Makefile + README.md
  bare/iso/        32-bit static initramfs init: mounts /dev, detects arch via
                   uname(), sets framebuffer/ALSA env and launches the matching
                   static game binary (minicraft-x86_64 or minicraft-i686)
assets/          original game resources (PNG spritesheet, WAV sounds)
scripts/         Python 3 asset packers (stdlib only) + the shared build engine
                 (minicraft.mk) used by every variant
docs/            screenshots and documentation
source/
  game.*           main loop, window creation, game state, win/death logic
  sdlcompat.h      absorbs the SDL 1.2 / SDL2 / SDL3 differences
  inputhandler.*   keyboard state (up/down/left/right/attack/menu)
  gfx/             screen buffers, spritesheet, font drawing, light map
  level/           level generation, tiles and tile behavior
  entity/          entity system: vtables, mobs, furniture, items, particles
  item/            items and tools (including power glove)
  crafting/        crafting recipes
  screen/          menus (title, inventory, crafting, containers, ...)
  sound/           SDL audio-callback mixer
  extern/          packed assets (icons_data.*, sound_data.c)
```

---

## VSCode

```sh
make vsconfig             # default (auto-detected SDL) configuration
make vsconfig SDL=1       # or any combination of SDL= / FB= / NO_AUDIO= / DEBUG=
```


`vsconfig` detects your toolchain (compiler path, target triple, system include directories via `gcc -E -Wp,-v`, gdb location) and writes:
- `.vscode/c_cpp_properties.json`, IntelliSense configured with the detected compiler, include paths and the defines of the requested build flavor.
- `.vscode/tasks.json`, tasks for every build variant (`build`, `build-debug`, `build-sdl3`, `build-sdl2`, `build-sdl1`, `build-fb`, `build-no-audio`), plus `run`, `clean` and `assets`, all wired to the GCC problem matcher.
- `.vscode/launch.json`, F5 debugging with gdb, including a `build-debug` pre-launch task (`make DEBUG=1`).
- `.vscode/settings.json`, workspace settings: compiler, `gnu11`, C headers, and the IntelliSense setup.

Requires GNU Make >= 4.0.

---

## Object-oriented style

The port is C, but it is written to **read as close to the Java original as
possible**. One class per `struct`, methods as function pointers installed by
the constructor, and the receiver passed explicitly as `this`:

```c
Tile* t = level->get_tile(level, x, y);             /* Java: level.getTile(x, y) */
t->stepped_on(t, level, x, y, entity);              /* Java: t.steppedOn(level, x, y, entity) */
int n = this->random.next_int(&this->random, 4);    /* Java: random.nextInt(4)   */
if (current_menu) current_menu->tick(current_menu); /* Java: if (menu != null) menu.tick(); */
```
---

## Releases & CI

Two GitHub Actions workflows build every variant from `HEAD` and publish a
release:

- **`make-release`**, a stable tagged release (`workflow_dispatch` with the
  `vX.Y.Z` version; it must match `source/version.h`).
- **`make-snapshot`**, a pre-release for the `-dev` series.

Each builds a **14-variant matrix** in parallel (Windows SDL1/2/3 × x64/i686,
Linux SDL1/2/3 × x64/i686, macOS SDL3 arm64, and the bootable multi-arch Linux
ISO), sharing one pipeline (`.github/actions/build-variant`) so the two
workflows can't drift. The **publish** job groups the per-variant artifacts
into four release zips, one per format:

```
minicraft_<v>_exe.zip   the Windows .exe
minicraft_<v>_elf.zip   the Linux .elf
minicraft_<v>_app.zip   the macOS .app
minicraft_<v>_iso.zip   the bootable multi-arch Linux ISO
```

---

## Status & contributing

This project is in **active development**. The goal is not only to keep the
original game alive and building on modern (and not so modern) platforms, but
also to expand it over time with new content and features, always respecting
the style and spirit of the 2011 original.

Any contribution is welcome: bug fixes, portability work, new features or
documentation. Open an issue or a pull request and jump in.

---

## Credits

- **Markus "Notch" Persson**, the original *Minicraft* for Ludum Dare 22.
- Java sources used as logic reference: [skeeto/Minicraft](https://github.com/skeeto/Minicraft).

*Fan-made port for preservation and learning purposes.*
