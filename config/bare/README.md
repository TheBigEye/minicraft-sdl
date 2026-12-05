# Bare-metal build config (bootable multi-arch Linux ISO)

Boots **Minicraft** directly as `/init` under a minimal Linux kernel on any
PC — **Legacy BIOS or UEFI** (x64 and IA-32), **i686 (32-bit) or x86_64
(64-bit)** — with no OS installation and no window manager.

## Artifact

**`minicraft-<v>-linux.iso`** — a hybrid **Limine v12.11.3** ISO (CD-ROM +
USB via `limine bios-install`) containing:

- **Two minimal all-builtin Linux kernels** (`vmlinuz-x86-64` and
  `vmlinuz-ia-32`, built out-of-tree from the same `allnoconfig` base):
  - Limine automatically picks the matching kernel via `${ARCH}` (`x86-64` on
    64-bit CPUs, `ia-32` on 32-bit i686 CPUs), and also offers explicit
    64-bit and 32-bit entries in the menu.
  - Universal Linux framebuffer `/dev/fb0`: `simpledrm` (`SYSFB_SIMPLEFB`)
    handles BIOS VBE and UEFI framebuffers out of the box and cleanly hands
    over to native DRM drivers (`bochs`, `cirrus`, `virtio-gpu`, `vboxvideo`,
    `vmwgfx`), with `vesafb`/`efifb` as fallback.
  - PS/2 (`atkbd`/`psmouse`) + USB 1.1/2.0/3.0 (`UHCI`/`OHCI`/`EHCI`/`XHCI`)
    HID input through `evdev`.
  - ALSA audio (`snd_hda_intel` + common codecs, `snd_intel8x0` AC'97,
    `snd_ens1371`).
  - `CONFIG_IA32_EMULATION=y` on the `x86_64` kernel so the shared 32-bit
    `/init` runs under both kernels.
- **One shared initramfs** (`initramfs.cpio.gz`):
  - `/init` — compiled statically for **i686 (32-bit)** so it runs on both
    kernels; mounts `/dev`, `/proc`, `/sys`, detects the running kernel
    architecture via `uname().machine`, scans `/dev/input/event*` for SDL
    evdev, launches the matching game binary, and powers off cleanly when the
    game exits.
  - `/usr/bin/minicraft-x86_64` — statically linked 64-bit game (SDL2 `/dev/fb0`
    driver + static ALSA).
  - `/usr/bin/minicraft-i686` — statically linked 32-bit game (SDL2 `/dev/fb0`
    driver + static ALSA).
  - `/usr/share/alsa/` — ALSA configuration files.

## Host requirements

A Linux host with:

- `make`, `python3`, `pkg-config`, `autoconf`, `automake`, `libtool`, `xorriso`
- Kernel build tools: `flex`, `bison`, `bc`, `libelf-dev`
- An x86_64 C compiler with static libc (`gcc`) and an i686 C compiler with
  static libc (`gcc-multilib` for `gcc -m32`, or a cross-compiler via
  `CC_I686=...`)
- Optionally `qemu-system-x86_64`, `qemu-system-i386` and `ovmf` to boot-test

`build.py` self-provisions static ALSA (x86_64 + i686), static SDL2 (x86_64 +
i686), prebuilt Limine and the Linux kernel source into `local/`.

## Usage

```sh
make bare                                    # ISO + dist/minicraft_<v>_iso.zip
make bare-run                                # build + boot in QEMU
BIOS=1 make -C config/bare run               # boot x86_64 in QEMU (SeaBIOS)
ARCH=i686 make -C config/bare run            # boot i686 32-bit in QEMU (SeaBIOS)
python3 config/bare/build.py --keep-local    # keep local/ cache for fast rebuilds
```

## Layout

| file                           | role                                                        |
|--------------------------------|-------------------------------------------------------------|
| `build.py`                     | host check + self-provisioning (x86_64 + i686) + handoff    |
| `Makefile`                     | `game-x86_64`, `game-i686`, `initramfs`, `kernels`, `iso`, `run` |
| `kernel.sh`                    | out-of-tree `allnoconfig` kernel builder (`x86_64` / `i386`) |
| `mkinitramfs.py`               | stdlib cpio-newc packer for the shared initramfs            |
| `limine.conf`                  | auto-arch (`${ARCH}`) + explicit 64-bit / 32-bit boot menu  |
| `iso/init.c`                   | 32-bit static `/init` that picks `minicraft-x86_64` or `i686` |
| `patches/sdl2-simplefb-kmsdrm.c` | SDL2 `/dev/fb0` framebuffer video driver (32/24/16 bpp)   |
