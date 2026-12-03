# Bare-metal build config (UEFI + bootable ISO)

The "run it with no OS and no window manager" direction, in two artifacts:

1. **`minicraft-uefi-x64.efi`** — the game compiled freestanding straight
   against the UEFI services: an SDL 2 surface implemented on the UEFI
   Graphics Output Protocol (framebuffer), Simple Text Input (keyboard),
   `GetTime` (clock) and `ConOut` (log), plus a small CRT (allocator, `main`).
   No SDL, no libc, no kernel, no sound (the UEFI spec has no audio API).
   Runs from the UEFI Shell, off a FAT32 stick as `EFI/BOOT/BOOTX64.EFI`, and
   as a menu entry in the ISO below. Escape quits (there is no window manager).

2. **`minicraft-<v>-linux-uefi.iso`** — a hybrid ISO (BIOS **and** UEFI) built
   around **Limine v12.11.3** as the universal bootloader:
   - a minimal Linux kernel (allnoconfig base) with the QEMU VGA framebuffer
     exposed as a DRM/KMS device (`bochs` DRM + fbdev emulation — what
     `SDL_VIDEODRIVER=KMSDRM` needs), PS/2 + USB input through evdev, and
     HDA/ALSA audio;
   - the game built **statically** against SDL2 (KMSDRM + ALSA), launched from
     a self-contained initramfs by a small C `init` that mounts `/dev` and
     execs it (see `iso/init.c`);
   - a Limine boot menu: **Minicraft (UEFI native, no audio)** (chainloads the
     `.efi`; hidden on BIOS via `if_fw_type`) and **Minicraft (Linux + audio)**.

   The ISO is assembled the way the Limine docs specify for a hybrid image:

   ```
   xorriso -as mkisofs -R -r -J \
       -b boot/limine/limine-bios-cd.bin -no-emul-boot -boot-load-size 4 \
       -boot-info-table \
       --efi-boot boot/limine/limine-uefi-cd.bin -efi-boot-part --efi-boot-image \
       -V MINICRAFT iso_root -o minicraft-<v>-linux-uefi.iso
   ```

   The KMSDRM framebuffer (`simpledrm`) needs the EFI framebuffer, so the
   Linux+audio path is guaranteed under **UEFI**; under BIOS the kernel boots
   but the game has no KMS device. (The native `.efi` entry is UEFI-only too.)

## Status

Done. The `.efi` (phase 2) and the kernel + ISO (phase 3) both build here;
`build.py` provisions Limine (prebuilt release asset), the pinned kernel
source, a static SDL2 (verified to carry the KMSDRM + ALSA backends) and a
static ALSA into `local/`. Building the kernel and assembling/booting the ISO
need a real Linux host with the kernel tools, SDL2/ALSA dev headers, xorriso
and (to boot) qemu/OVMF.

## Usage

```
make bare            # .efi + ISO + dist/minicraft_<v>_iso.zip
make bare-run        # same, then boot the ISO in QEMU (OVMF; BIOS=1 for SeaBIOS)
python3 config/bare/build.py --run --keep-local
```

## Layout

| file                 | role                                                        |
|----------------------|-------------------------------------------------------------|
| `build.py`           | host check + self-provisioning + handoff to the Makefile     |
| `Makefile`           | `uefi`, `game-linux`, `initramfs`, `kernel`, `iso`, `run`    |
| `kernel.sh`          | allnoconfig + curated config -> `vmlinuz` (with a re-check)  |
| `mkinitramfs.py`     | stdlib cpio-newc packer for the initramfs                   |
| `limine.conf`        | the two-entry boot menu                                      |
| `uefi/`              | the freestanding UEFI shim (crt, SDL-over-GOP, entry)        |
| `iso/`               | the initramfs `init`                                         |
