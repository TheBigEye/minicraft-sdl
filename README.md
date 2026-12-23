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
| FreeBSD | `pkg install gmake pkgconf sdl3` (build with `gmake CC=cc SDL=3`) |
| OpenBSD | `pkg_add gmake sdl3` (build with `gmake CC=cc SDL=3`) |
| NetBSD | `pkg_add -uu gmake pkgconf SDL3` (build with `gmake CC=cc SDL=3`, `/usr/pkg/bin` in `PATH`) |
| macOS (Homebrew) | Xcode command line tools (Apple clang, `make`), then `brew install pkgconf sdl3`. Homebrew does not package SDL 1.2, so SDL3 is the supported flavor on macOS. |
| Windows x64 (MSYS2 UCRT64) | `mingw-w64-ucrt-x86_64-gcc`, `make`, `mingw-w64-ucrt-x86_64-sdl3` |
| Windows x86 (32-bit) | MSYS2 no longer provides a usable 32-bit toolchain, so the 32-bit release is cross-compiled on Linux: `gcc-mingw-w64-i686-win32`, `g++-mingw-w64-i686-win32`, then `make CC=i686-w64-mingw32-gcc-win32 SDL=3` with a static SDL3 built by CMake for `-DCMAKE_SYSTEM_NAME=Windows` |
| Windows ARM64 (MSYS2 CLANGARM64) | `mingw-w64-clang-aarch64-clang`, `mingw-w64-clang-aarch64-pkgconf`, `mingw-w64-clang-aarch64-sdl3` (or `llvm-mingw` cross-compiler) |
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
make linux    # every Linux target      -> dist/minicraft_<v>_linux-*.zip
make win      # every Windows target    -> dist/minicraft_<v>_win-*.zip
make mac      # every macOS target      -> dist/minicraft_<v>_mac-*.zip
make haiku    # native x64 on Haiku, cross x86 on Linux
make serenity # SerenityOS x64 (SDK + SDL2 Ports in Docker)
make riscos   # RISC OS ARM32 (GCCSDK + SDL3 cross-build)
make freedos  # FreeDOS x86 (DJGPP + SDL3, no audio)
make bare     # bootable Linux ISO      -> dist/minicraft_<v>_iso-any.zip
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
make bare       # ISO + dist/minicraft_<v>_iso-any.zip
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
| `make linux` / `win` / `mac` | Every target for that platform -> per-target zips (self-provisioning) |
| `make r36s` | R36S (ArkOS / dArkOS) PortMaster port -> `dist/minicraft_<v>_r36s-arm64.zip`, see [`config/r36s`](config/r36s/README.md) |
| `make bare` | Bootable multi-arch Linux ISO -> `dist/minicraft_<v>_iso-any.zip` |
| `make bare-run` | `make bare`, then boot the ISO in QEMU |
| `make clean` | Remove `build/`, `dist/`, `local/` and stray objects |
| `make assets` | Force re-packing of `assets/*.png`/`*.wav` and the sine table into C arrays (needs `python3`) |
| `make vsconfig` | Generate `.vscode/` configuration for this machine |

Platform targets take engine options through `EXTRA`, e.g.
`make linux EXTRA=--variants=linux-x64` or `make bare EXTRA=--run --keep-local`.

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
scripts/         Python 3 asset/table packers (stdlib only) + the shared build engine
                 (minicraft.mk) used by every variant
docs/            screenshots and documentation
source/
  game.*           main loop, window creation, game state, win/death logic
  sdl_compat.h     absorbs the SDL 1.2 / SDL2 / SDL3 differences
  input_handler.*  keyboard state (input_up/input_down/input_left/input_right/input_attack/input_menu)
  gfx/             screen buffers, spritesheet, font drawing, light map
  level/           level generation, tiles and tile behavior
  entity/          entity system: vtables, mobs, furniture, items, particles
  item/            items and tools (including power glove)
  crafting/        crafting recipes
  screen/          menus (title, inventory, crafting, containers, ...)
  sound/           SDL audio-callback mixer
  utils/           javalang.h (the Java vocabulary), ArrayList, java.util.Random, clock,
                   fastmath (table-driven sin/cos for the 3D view)
  extern/          packed assets (icons_data.*, sound_data.c, math_data.h)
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
if (game_menu) game_menu->tick(game_menu);           /* Java: if (menu != null) menu.tick(); */
if (instanceof(e, ENTITY_PLAYER)) { ... }           /* Java: if (e instanceof Player) { ... } */
```

`source/utils/javalang.h` is the vocabulary that makes this read like Java, and
all of it is free at run time (macros and `static inline` functions):

| Java                         | C                                        |
|------------------------------|------------------------------------------|
| `public` / `private` / `static` / `final` | `PUBLIC` / `PRIVATE` / `STATIC` / `FINAL` |
| `@Override`                  | `OVERRIDE`                               |
| `boolean`, `null`, `byte`, `String` | the same names (`byte` is unsigned, as Minicraft's `& 0xff` expects) |
| `new T()`, `new T[n]`        | `new(T)`, `new_array(T, n)`              |
| `x instanceof Player`        | `instanceof(x, ENTITY_PLAYER)`           |
| `for (Entity e : list)`      | `for_each(Entity*, e, list)`             |
| `@Override` in a constructor | `override(this->entity, tick, airwizard_tick)` |
| every `@Override` of a class | `override_all(this->entity, airwizard, tick, render, die)` |
| `array.length`               | `array_length(array)`                    |
| `Math.min/max/abs/clamp`     | `math_min` `math_max` `math_abs` `math_clamp` |
| `String.format` into a buffer | `string_format(buf, fmt, ...)` (bounded by the array's own size) |

### Methods and inheritance

A class declares each method **once**, as the prototype of its base
implementation, and the struct slot takes its type from that prototype with
`method()`. There is no `typedef` per method and no cast in the constructors.
A subclass constructor overrides slots by name, the way Java overrides by name:

```c
/* entity.h: the slot is typed by the base implementation */
PUBLIC void entity_tick(Entity* this);
struct Entity { method(entity_tick) tick; /* ... */ };

/* airwizard.c: installs airwizard_tick, airwizard_render, ... */
override_all(this->mob.entity, airwizard, tick, render, touched_by, die, do_hurt);
```

The class that declares the methods does the same in its own constructor with
`implement_all(this, entity, tick, render, ...)` (same macro, no `@Override`
implied).

Each name `m` installs `airwizard_m`, so the function is never spelled twice.
The conversion to the slot's type happens inside `override()`, as the old
casts did (the signatures of the subclasses' `this` differ from the base's),
so it is as unchecked as before, but it is written once, in `javalang.h`, and
`override_all` expands to plain stores: the generated code is identical to
hand-written assignments.

The VS Code C/C++ extension is not always in GNU mode and then does not know
`__typeof__` or the `__builtin_*` functions these macros use, so
`javalang.h` gives it simpler stand-ins behind `#ifdef __INTELLISENSE__`
(real compilers never see them). `make vsconfig` generates a GNU-mode
configuration (`gnu11`, a `*-gcc-*` IntelliSense mode).

`for_each` is Java's enhanced `for` over an `ArrayList` (a list or a pointer to
one); `break`, `continue` and `return` work inside it. A loop that removes
elements while walking the list keeps its index, as in Java.

### Naming

One rule per kind of name, so any file reads like any other:

- **Types** are PascalCase, as Java classes: `Player`, `TileId`, `MenuId`.
- **Enum constants** carry the enum's name as a prefix: `TILE_GRASS`,
  `ENTITY_PLAYER`, `ITEM_TOOL`, `TOOL_AXE`, `MENU_TITLE`, `SOUND_PICKUP`.
- **Methods** are the lowercase class name, an underscore and the Java name in
  snake_case: `player_find_start_pos()`; the receiver is always `this`, and a
  function that replaces a base-class method is marked `OVERRIDE`.
- **Static fields** are `class_camelCase` (`game_gameTime`, `input_up`,
  `resource_wood`); static constants are `CLASS_NAME` (`TOOLITEM_MAX_LEVEL`).
- **Files** are the class name in snake_case (`power_glove_item.c`) and header
  guards are the path in capitals (`ENTITY_MOB_H_`).
---

## Releases & CI

Two GitHub Actions workflows build every release target from `HEAD` and
publish a release (both also provide a **Test build mode** checkbox to run
all builds and verify zip packaging without creating a GitHub Release or tag):

- **`make-release`**, a stable tagged release (`workflow_dispatch` with the
  `vX.Y.Z` version; must match `source/version.h`).
- **`make-snapshot`**, a pre-release for the `-dev` series.

Both workflows share the same composite pipeline
(`.github/actions/build-variant`) so they stay in sync. Each target packages
its own release zip (`minicraft_<v>_<target>.zip`):

```
minicraft_<v>_win-x64.zip       Windows x86_64 (UCRT64, SDL3)
minicraft_<v>_win-x86.zip       Windows i686   (MINGW32, SDL3)
minicraft_<v>_win-arm64.zip     Windows ARM64  (CLANGARM64, SDL3)
minicraft_<v>_mac-arm64.zip     macOS Apple Silicon (static SDL3 .app bundle)
minicraft_<v>_mac-intel.zip     macOS Intel x86_64  (static SDL3 .app bundle)
minicraft_<v>_linux-x64.zip     Linux x86_64  (static SDL3, framebuffer)
minicraft_<v>_linux-x86.zip     Linux i686    (static SDL3, framebuffer)
minicraft_<v>_linux-arm64.zip   Linux ARM64   (static SDL3, framebuffer)
minicraft_<v>_linux-armv7.zip   Linux ARMv7   (static SDL3, framebuffer)
minicraft_<v>_linux-riscv64.zip Linux RISC-V  (static SDL3, framebuffer)
minicraft_<v>_freebsd-x64.zip   FreeBSD x86_64 (SDL3)
minicraft_<v>_freebsd-arm64.zip FreeBSD ARM64  (SDL3)
minicraft_<v>_openbsd-x64.zip   OpenBSD x86_64 (SDL3)
minicraft_<v>_openbsd-arm64.zip OpenBSD ARM64  (SDL3)
minicraft_<v>_netbsd-x64.zip    NetBSD x86_64  (SDL3)
minicraft_<v>_haiku-x64.zip     Haiku x86_64 (SDL3)
minicraft_<v>_haiku-x86.zip     Haiku x86 hybrid / GCC13 ABI (static SDL3)
minicraft_<v>_serenity-x64.zip  SerenityOS x86_64 (SDL2 Ports, matching OS revision)
minicraft_<v>_riscos-arm32.zip  RISC OS ARM32 (static SDL3)
minicraft_<v>_freedos-x86.zip   FreeDOS x86 (DJGPP, static SDL3, no audio)
minicraft_<v>_iso-any.zip       Bootable multi-arch Linux ISO (BIOS+UEFI, i686+x86_64)
minicraft_<v>_r36s-arm64.zip    R36S PortMaster port (AArch64, system SDL2)
```

In **Test build mode**, the `publish` job verifies every `.zip` archive with
`unzip -t` and uploads them as a workflow artifact (7-day retention) instead
of publishing a release.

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
