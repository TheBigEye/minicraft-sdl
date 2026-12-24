#!/bin/sh
# =============================================================================
# config/bare/kernel.sh -- configure and build a minimal Linux kernel for the ISO
#
# Usage: kernel.sh KERNEL_SRC OUT_DIR
#   KERNEL_SRC  unpacked kernel source tree (linux-<ver>)
#   OUT_DIR     directory where vmlinuz-<arch> and obj-<arch>/ are written
#
# Env:
#   ARCH           x86_64 (default) or i386
#   CROSS_COMPILE  optional cross-compiler prefix (e.g. i686-linux-)
#   JOBS           parallelism (default nproc)
#   SKIP_BUILD     if non-empty, configure + verify only (skip bzImage)
#
# The build is out-of-tree (O=...) and starts from allnoconfig plus a curated
# all-builtin config with no modules, so both kernels compile from the same
# read-only source tree. Neither kernel embeds the initramfs: Limine loads the
# shared /boot/initramfs.cpio.gz for both through module_path.
#
# Capabilities enabled:
#   * initramfs (gzip), devtmpfs, procfs, sysfs;
#   * x86_64: IA32_EMULATION, so the shared 32-bit /init runs on the 64-bit
#     kernel, and EFI_MIXED, so the 64-bit kernel boots from 32-bit UEFI;
#   * i386: M686 (Pentium Pro, Limine's minimum), HIGHMEM4G, EFI;
#   * /dev/fb0 on BIOS and UEFI, real hardware and VMs: simpledrm (VBE and
#     UEFI) handing over to bochs, cirrus, virtio-gpu, vboxvideo or vmwgfx,
#     with vesafb and efifb as fallbacks;
#   * input: PS/2 (atkbd, psmouse) and USB 1.1/2.0/3.0 HID (UHCI, OHCI, EHCI,
#     XHCI), exposed through evdev;
#   * audio: ALSA HDA (common codecs), Intel AC'97 (intel8x0), Ensoniq
#     (ens1371).
#
# After olddefconfig every critical option is re-checked against .config, and
# the build stops if one was dropped by an unmet dependency.
# =============================================================================
set -e

if [ -z "$1" ] || [ -z "$2" ]; then
    echo "usage: kernel.sh KERNEL_SRC OUT_DIR" >&2
    exit 2
fi
KSRC="$1"
OUT="$2"
ARCH="${ARCH:-x86_64}"
CROSS_COMPILE="${CROSS_COMPILE:-}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"

# Resolve the paths to absolute before cd'ing into the kernel source tree.
case "$KSRC" in
    /*) ;;
    *) KSRC="$(pwd)/$KSRC" ;;
esac
case "$OUT" in
    /*) ;;
    *) OUT="$(pwd)/$OUT" ;;
esac

case "$ARCH" in
    x86_64)
        VMLINUZ_NAME="vmlinuz-x86-64"
        KBUILD="$OUT/obj-x86_64"
        ;;
    i386)
        VMLINUZ_NAME="vmlinuz-ia-32"
        KBUILD="$OUT/obj-i386"
        ;;
    *)
        echo "[kernel] ERROR: unsupported ARCH '$ARCH' (expected x86_64 or i386)" >&2
        exit 2
        ;;
esac

mkdir -p "$OUT" "$KBUILD"

# Drop stale in-tree artifacts, so the out-of-tree build (O=$KBUILD) does not
# fail with "source tree is not clean".
if [ -f "$KSRC/.config" ]; then
    make -C "$KSRC" mrproper
fi

KMAKE() {
    if [ -n "$CROSS_COMPILE" ]; then
        make -C "$KSRC" O="$KBUILD" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE" "$@"
    else
        make -C "$KSRC" O="$KBUILD" ARCH="$ARCH" "$@"
    fi
}

echo "[kernel] $ARCH allnoconfig (out-of-tree: $KBUILD)"
KMAKE allnoconfig

cfg() { "$KSRC/scripts/config" --file "$KBUILD/.config" "$1" "$2"; }

# --- architecture-specific core ----------------------------------------------
if [ "$ARCH" = "x86_64" ]; then
    cfg --enable CONFIG_64BIT
    # The shared 32-bit /init runs natively on the 64-bit kernel.
    cfg --enable CONFIG_IA32_EMULATION
    cfg --enable CONFIG_ACPI
    cfg --enable CONFIG_EFI
    cfg --enable CONFIG_EFI_STUB
    cfg --enable CONFIG_EFI_MIXED
    cfg --enable CONFIG_EFI_VARS
else
    # 32-bit i686, Pentium Pro, the same baseline as Limine. HIGHMEM4G reaches
    # 4 GiB of RAM without PAE on older i686 CPUs.
    cfg --disable CONFIG_64BIT
    cfg --enable CONFIG_M686
    cfg --enable CONFIG_HIGHMEM4G
    cfg --enable CONFIG_ACPI
    cfg --enable CONFIG_EFI
    cfg --enable CONFIG_EFI_STUB
    cfg --enable CONFIG_EFI_VARS
fi

# --- core: external gzip initramfs + /dev + virtual filesystems --------------
cfg --enable CONFIG_BLK_DEV_INITRD
cfg --enable CONFIG_RD_GZIP
cfg --enable CONFIG_DEVTMPFS
cfg --enable CONFIG_DEVTMPFS_MOUNT
cfg --enable CONFIG_TMPFS
cfg --enable CONFIG_PROC_FS
cfg --enable CONFIG_SYSFS
cfg --enable CONFIG_PRINTK
cfg --enable CONFIG_TTY
cfg --enable CONFIG_VT
cfg --enable CONFIG_VT_CONSOLE
cfg --enable CONFIG_UNIX98_PTYS
cfg --enable CONFIG_FUTEX
cfg --enable CONFIG_COMPAT_32BIT_TIME
cfg --enable CONFIG_HIGH_RES_TIMERS
cfg --enable CONFIG_SYSVIPC
cfg --enable CONFIG_EPOLL
cfg --enable CONFIG_SIGNALFD
cfg --enable CONFIG_TIMERFD
cfg --enable CONFIG_EVENTFD
cfg --enable CONFIG_SHMEM
cfg --enable CONFIG_AIO
cfg --enable CONFIG_MULTIUSER

# --- PCI (video, audio, USB host controllers) --------------------------------
cfg --enable CONFIG_PCI
cfg --enable CONFIG_PCI_MSI

# --- framebuffer & DRM (BIOS VBE + UEFI + real hardware + VMs) ---------------
# simpledrm (through SYSFB_SIMPLEFB) provides /dev/fb0 on any BIOS (VBE) or UEFI
# framebuffer Limine sets up, and hands it over when a native DRM driver (bochs
# on QEMU stdvga, virtio-gpu, cirrus, vboxvideo, vmwgfx) probes the PCI GPU.
# FB_VESA and FB_EFI stay as fallbacks for a firmware mode simplefb rejects.
cfg --enable CONFIG_FB
cfg --enable CONFIG_FRAMEBUFFER_CONSOLE
cfg --enable CONFIG_SYSFB
cfg --enable CONFIG_SYSFB_SIMPLEFB
cfg --enable CONFIG_DRM
cfg --enable CONFIG_DRM_FBDEV_EMULATION
cfg --enable CONFIG_DRM_SIMPLEDRM
cfg --enable CONFIG_DRM_BOCHS
cfg --enable CONFIG_DRM_CIRRUS_QEMU
cfg --enable CONFIG_VIRTIO
cfg --enable CONFIG_VIRTIO_PCI
cfg --enable CONFIG_DRM_VIRTIO_GPU
cfg --enable CONFIG_DRM_VBOXVIDEO
cfg --enable CONFIG_DRM_VMWGFX
cfg --enable CONFIG_FB_VESA
cfg --enable CONFIG_FB_EFI
cfg --enable CONFIG_VGA_CONSOLE
cfg --enable CONFIG_DUMMY_CONSOLE

# --- input: evdev (what SDL reads) + PS/2 + USB 1.1/2.0/3.0 HID --------------
cfg --enable CONFIG_INPUT
cfg --enable CONFIG_INPUT_EVDEV
cfg --enable CONFIG_INPUT_KEYBOARD
cfg --enable CONFIG_INPUT_MOUSE
cfg --enable CONFIG_SERIO
cfg --enable CONFIG_SERIO_I8042
cfg --enable CONFIG_KEYBOARD_ATKBD
cfg --enable CONFIG_MOUSE_PS2
cfg --enable CONFIG_USB_SUPPORT
cfg --enable CONFIG_USB
cfg --enable CONFIG_USB_PCI
cfg --enable CONFIG_USB_XHCI_HCD
cfg --enable CONFIG_USB_XHCI_PCI
cfg --enable CONFIG_USB_EHCI_HCD
cfg --enable CONFIG_USB_EHCI_PCI
cfg --enable CONFIG_USB_OHCI_HCD
cfg --enable CONFIG_USB_OHCI_HCD_PCI
cfg --enable CONFIG_USB_UHCI_HCD
cfg --enable CONFIG_HID
cfg --enable CONFIG_HID_GENERIC
cfg --enable CONFIG_USB_HID

# --- audio: ALSA (Intel HDA + AC'97 + Ensoniq AudioPCI) ----------------------
cfg --enable CONFIG_SOUND
cfg --enable CONFIG_SND
cfg --enable CONFIG_SND_PCI
cfg --enable CONFIG_SND_PCM
cfg --enable CONFIG_SND_TIMER
cfg --enable CONFIG_SND_HDA
cfg --enable CONFIG_SND_HDA_CORE
cfg --enable CONFIG_SND_HDA_INTEL
cfg --enable CONFIG_SND_HDA_CODEC_GENERIC
cfg --enable CONFIG_SND_HDA_CODEC_CIRRUS
cfg --enable CONFIG_SND_HDA_CODEC_REALTEK
cfg --enable CONFIG_SND_HDA_CODEC_ANALOG
cfg --enable CONFIG_SND_HDA_CODEC_SIGMATEL
cfg --enable CONFIG_SND_HDA_CODEC_VIA
cfg --enable CONFIG_SND_HDA_CODEC_CONEXANT
cfg --enable CONFIG_SND_HDA_CODEC_HDMI
cfg --enable CONFIG_SND_INTEL8X0
cfg --enable CONFIG_SND_ENS1371

# --- consoles (serial for diagnostics, VGA/fbcon for the screen) -------------
cfg --enable CONFIG_SERIAL_8250
cfg --enable CONFIG_SERIAL_8250_CONSOLE
cfg --enable CONFIG_SERIAL_CORE_CONSOLE

# --- firmware loading (some HDA codecs load firmware) ------------------------
cfg --enable CONFIG_FW_LOADER

# --- userland: ELF loader ----------------------------------------------------
cfg --enable CONFIG_BINFMT_ELF
cfg --enable CONFIG_BINFMT_SCRIPT

# --- all-builtin + lean ------------------------------------------------------
cfg --disable CONFIG_MODULES
cfg --disable CONFIG_DEBUG_INFO

echo "[kernel] $ARCH olddefconfig"
KMAKE olddefconfig

# --- verify the drivers the game actually needs survived ---------------------
verify() {
    for opt in "$@"; do
        if ! grep -q "^$opt=y" "$KBUILD/.config"; then
            echo "[kernel] ERROR ($ARCH): $opt is not enabled in .config" >&2
            grep "$opt" "$KBUILD/.config" || echo "  (not present)"
            echo "[kernel] a dependency is missing; the ISO kernel would not work." >&2
            exit 1
        fi
    done
}

verify CONFIG_DRM_SIMPLEDRM CONFIG_DRM_BOCHS CONFIG_DRM_FBDEV_EMULATION \
       CONFIG_SYSFB_SIMPLEFB CONFIG_FB_VESA \
       CONFIG_SND_HDA_INTEL CONFIG_SND_INTEL8X0 \
       CONFIG_USB_HID CONFIG_INPUT_EVDEV CONFIG_SERIAL_8250 \
       CONFIG_DEVTMPFS CONFIG_BLK_DEV_INITRD CONFIG_RD_GZIP \
       CONFIG_BINFMT_ELF CONFIG_PCI CONFIG_FUTEX CONFIG_COMPAT_32BIT_TIME

if [ "$ARCH" = "x86_64" ]; then
    verify CONFIG_64BIT CONFIG_IA32_EMULATION CONFIG_EFI_STUB
else
    verify CONFIG_M686 CONFIG_EFI_STUB
fi

if [ -n "${SKIP_BUILD:-}" ]; then
    echo "[kernel] SKIP_BUILD set -- $ARCH config resolved and verified; skipping bzImage."
    exit 0
fi

echo "[kernel] building $ARCH bzImage (-j$JOBS)"
KMAKE -j"$JOBS" bzImage

cp "$KBUILD/arch/x86/boot/bzImage" "$OUT/$VMLINUZ_NAME"
echo "[kernel] wrote $OUT/$VMLINUZ_NAME"
