#!/bin/sh
# =============================================================================
# config/bare/kernel.sh -- configure and build the minimal kernel for the ISO
#
# Usage: kernel.sh KERNEL_SRC OUT_DIR
#   KERNEL_SRC  unpacked kernel source tree (linux-<ver>)
#   OUT_DIR     where to write the bootable vmlinuz (bzImage)
#
# Env:
#   ARCH   (default x86_64)
#   JOBS   (default nproc)
#
# The kernel is built from allnoconfig + a small curated set, all-builtin (no
# modules), so the initramfs does not need a /lib/modules tree and the build
# stays fast on a CI runner. It enables exactly what the ISO boot needs:
#   * an initramfs as root + a devtmpfs /dev;
#   * the EFI framebuffer as a DRM/KMS device (simpledrm) for SDL2 KMSDRM --
#     this is the UEFI path; in BIOS mode there is no EFI framebuffer, so the
#     game's KMSDRM device is only guaranteed under UEFI (the .efi entry is
#     UEFI-only too);
#   * ALSA HDA audio (QEMU's default HDA sound card + common codecs);
#   * PS/2 + USB input, exposed through evdev (what SDL reads);
#   * a serial + VGA console for the boot messages.
#
# After olddefconfig the key drivers are re-checked against .config and the
# build stops loudly if any got switched off by an unmet dependency.
#
# Requires the normal kernel build tools: make, a C compiler, flex, bison and
# libelf (your distro's 'linux-headers' build deps / 'kbuild' package).
# =============================================================================
set -e

if [ -z "$1" ] || [ -z "$2" ]; then
    echo "usage: kernel.sh KERNEL_SRC OUT_DIR" >&2
    exit 2
fi
KSRC="$1"
OUT="$2"
ARCH="${ARCH:-x86_64}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"

cd "$KSRC"

echo "[kernel] $ARCH allnoconfig (lean base)"
make ARCH="$ARCH" allnoconfig

# scripts/config edits .config in place; olddefconfig resolves the selects and
# defaults for everything below.
cfg() { ./scripts/config "$1" "$2"; }

# --- core: initramfs as root + /dev + the fs the init/game touches -----------
cfg --enable CONFIG_BLK_DEV_INITRD
cfg --enable CONFIG_DEVTMPFS
cfg --enable CONFIG_DEVTMPFS_MOUNT
cfg --enable CONFIG_TMPFS
cfg --enable CONFIG_PROC_FS
cfg --enable CONFIG_SYSFS

# --- EFI (the kernel runs as an EFI app under Limine; simpledrm needs this) --
cfg --enable CONFIG_EFI
cfg --enable CONFIG_EFI_VARS

# --- framebuffer: the EFI framebuffer as a DRM/KMS device (simpledrm) --------
cfg --enable CONFIG_DRM
cfg --enable CONFIG_DRM_KMS_HELPER
cfg --enable CONFIG_DRM_SIMPLEFB
cfg --enable CONFIG_DRM_FBDEV_EMULATION
cfg --enable CONFIG_VGA_CONSOLE
cfg --enable CONFIG_DUMMY_CONSOLE

# --- PCI (ALSA HDA + USB XHCI are PCI devices) -------------------------------
cfg --enable CONFIG_PCI
cfg --enable CONFIG_PCI_MSI

# --- input: evdev (what SDL reads) + PS/2 + USB HID --------------------------
cfg --enable CONFIG_INPUT
cfg --enable CONFIG_INPUT_EVDEV
cfg --enable CONFIG_INPUT_KEYBOARD
cfg --enable CONFIG_INPUT_MOUSE
cfg --enable CONFIG_SERIO
cfg --enable CONFIG_SERIO_I8042
cfg --enable CONFIG_KEYBOARD_ATKBD
cfg --enable CONFIG_USB
cfg --enable CONFIG_USB_XHCI_HCD
cfg --enable CONFIG_USB_EHCI_HCD
cfg --enable CONFIG_USB_HID
cfg --enable CONFIG_USB_HID_GENERIC

# --- audio: ALSA HDA (QEMU's default sound card + common codecs) -------------
cfg --enable CONFIG_SND
cfg --enable CONFIG_SND_PCM
cfg --enable CONFIG_SND_TIMER
cfg --enable CONFIG_SND_HDA
cfg --enable CONFIG_SND_HDA_CORE
cfg --enable CONFIG_SND_HDA_INTEL
cfg --enable CONFIG_SND_HDA_CODEC_GENERIC
cfg --enable CONFIG_SND_HDA_CODEC_CIRRUS
cfg --enable CONFIG_SND_HDA_CODEC_REALTEK

# --- consoles (serial for the log, VGA for the screen) -----------------------
cfg --enable CONFIG_SERIAL_8250
cfg --enable CONFIG_SERIAL_8250_CONSOLE
cfg --enable CONFIG_SERIAL_CORE_CONSOLE

# --- firmware loading (some HDA codecs load firmware) ------------------------
cfg --enable CONFIG_FW_LOADER

# --- all-builtin + lean ------------------------------------------------------
cfg --disable CONFIG_MODULES
cfg --disable CONFIG_DEBUG_INFO

echo "[kernel] olddefconfig"
make ARCH="$ARCH" olddefconfig

# --- verify the drivers the game actually needs survived ---------------------
# olddefconfig switches an option off if a hard dependency is missing; if any of
# these is not =y the game cannot boot, so fail with the exact culprit.
verify() {
    for opt in "$@"; do
        if ! grep -q "^$opt=y" .config; then
            echo "[kernel] ERROR: $opt is not enabled in .config" >&2
            grep "^CONFIG_$opt" .config || echo "  (not present)"
            echo "[kernel] a dependency is missing; the ISO kernel would not work." >&2
            exit 1
        fi
    done
}
verify CONFIG_DRM_SIMPLEFB CONFIG_SND_HDA_INTEL CONFIG_USB_HID \
       CONFIG_INPUT_EVDEV CONFIG_SERIAL_8250 CONFIG_DEVTMPFS \
       CONFIG_BLK_DEV_INITRD CONFIG_PCI

echo "[kernel] building bzImage (lean config, -j$JOBS)"
make ARCH="$ARCH" -j"$JOBS" bzImage

mkdir -p "$OUT"
cp "arch/$ARCH/boot/bzImage" "$OUT/vmlinuz"
echo "[kernel] wrote $OUT/vmlinuz"
