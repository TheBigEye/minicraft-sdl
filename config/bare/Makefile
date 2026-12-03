# =============================================================================
# config/bare/Makefile -- bare-metal build (UEFI app now, Limine ISO later)
#
#   make -C config/bare            build the UEFI application objects and
#                                  link minicraft-uefi-x64.efi (phase 2)
#   make -C config/bare uefi       just the .efi
#   make -C config/bare zip        pack dist/bare into the release zip
#   make -C config/bare run        boot the .efi in QEMU (OVMF, GOP + PS/2)
#   make -C config/bare clean      wipe the platform's build/ and dist/ bits
#
# Phase 3 (the Limine hybrid ISO + the minimal-kernel Linux boot option)
# lands in the same file as the `iso` / `kernel` / `initramfs` targets.
#
# This file is self-contained on purpose: the bare platform has no SDL
# variant (the game is shimmed onto the UEFI protocols in the uefi/ tree
# here), so
# it does not drive the root SDL engine. The only shared bits are the
# version/zip naming and the "run build.py first" contract, mirrored below.
# Run config/bare/build.py first: it resolves the C compiler, the PE/COFF
# linker, QEMU and OVMF, and writes local/env-bare.mk.
# =============================================================================

PYTHON ?= python3
ROOT   ?= ../..

MAJOR   := $(shell sed -n 's/^#define MAJOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
MINOR   := $(shell sed -n 's/^#define MINOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
PATCH   := $(shell sed -n 's/^#define PATCH[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
VERSION := $(MAJOR).$(MINOR).$(PATCH)

ZTAG    := iso
# Absolute, so the out-of-tree objects land under the repo root regardless of
# the cwd make is invoked from (config/bare).
BUILDDIR := $(ROOT)/build/bare
DISTDIR  := $(ROOT)/dist/bare
PLATDIR  := $(DISTDIR)
ZIPNAME  := minicraft_$(VERSION)_$(ZTAG).zip

SRC   := $(ROOT)/source
HERE  := $(ROOT)/config/bare
SHIM  := $(HERE)/uefi

# The orchestrator (build.py) must have run first.
ifeq ($(wildcard $(ROOT)/local/env-bare.mk),)
$(error run config/bare/build.py first -- it resolves the toolchain and writes local/env-bare.mk)
endif
include $(ROOT)/local/env-bare.mk

# --- sources -----------------------------------------------------------------
# Every .c under source/ plus the freestanding shim (its own crt +
# SDL-over-GOP + entry). The shim (uefi/) and the initramfs init (iso/) live
# next to this Makefile -- outside source/ on purpose: both carry their own
# main(), and keeping them out of source/ keeps the SDL game at exactly 72
# sources with no exclusions needed.
GAME_SRCS := $(shell find $(SRC) -name '*.c' | sort)
SHIM_SRCS := $(SHIM)/crt.c $(SHIM)/math.c $(SHIM)/sdl_shim.c $(SHIM)/uefi_main.c
SRCS := $(GAME_SRCS) $(SHIM_SRCS)
OBJS := $(GAME_SRCS:$(SRC)/%.c=$(BUILDDIR)/%.o) \
        $(SHIM_SRCS:$(SHIM)/%.c=$(BUILDDIR)/uefi/%.o)

# --- compile flags -----------------------------------------------------------
# Freestanding: no libc/libm (the shim provides them in crt.c / math.c),
# no builtins that would bypass the shim, no stack protector (there is no
# guard page in the UEFI pool). -fno-strict-aliasing keeps the double/float
# paths in the game safe. The shim headers shadow the system ones via -I.
UEFI_CFLAGS := -O2 -ffreestanding -fno-builtin -fno-stack-protector \
               -fno-strict-aliasing -std=gnu11 \
               -I$(SRC) -I$(SHIM)/shim -DNO_AUDIO=1 $(UEFI_CFLAGS_EXTRA)

# --- PE/COFF link command (strategy resolved by build.py) --------------------
# clang-uefi (preferred): clang compiles AND links the image with its uEFI
#   target, which sets the PE subsystem to IMAGE_SUBSYSTEM_EFI_APPLICATION and
#   the entry for us -- the canonical LLVM EFI recipe, no script needed. The
#   compile therefore also targets uEFI (same codegen, PE object format).
# lld (fallback): objects from gcc, linked with ld.lld into a PEP image; the
#   linker script + explicit subsystem/entry make it a proper EFI app.
# clang targets uEFI explicitly (64-bit implied); gcc needs -m64 stated.
ifneq ($(UEFI_PE),clang-uefi)
    UEFI_CFLAGS += -m64
endif

ifeq ($(UEFI_PE),clang-uefi)
    UEFI_CFLAGS += --target=x86_64-unknown-uefi
    UEFI_LINK   := clang --target=x86_64-unknown-uefi -nostdlib -Wl,-e,efi_main
else ifeq ($(UEFI_PE),lld)
    UEFI_LINK   := ld.lld -m elf_x86_64_pep -T $(SHIM)/uefi.lds -e efi_main --subsystem 10
else ifneq ($(UEFI_PE_LINK),)
    UEFI_LINK   := $(UEFI_PE_LINK)
endif

UEFI_BIN := $(PLATDIR)/minicraft-uefi-x64.efi

# --- phase 3: Linux game, initramfs, kernel, Limine ISO ---------------------
# The orchestrator (build.py) resolves these into local/env-bare.mk. They are
# empty on a host that only does the phase-2 .efi, which is fine: the phase-3
# targets then fail with a clear "run build.py" message.
SDL2_INC     ?=
# Full static link line for SDL2 (e.g. "-L/prefix/lib -lSDL2 -ldrm -lasound
# -ludev"), computed by build.py from `pkg-config --static --libs sdl2` so the
# exact private dependencies of the built SDL2 are pulled in.
SDL2_LIBS    ?=
# Full static link line for ALSA (e.g. "-L/prefix/lib -lasound"), from
# `pkg-config --static --libs alsa`. Duplicates of what SDL2_LIBS carries are
# harmless (the linker de-duplicates).
ALSA_LIBS    ?=
KERNEL_SRC   ?=
LIMINE_DIR   ?=
XORRISO      ?= $(shell command -v xorriso 2>/dev/null)

GL_SRC   := $(BUILDDIR)/game-linux
GAME_BIN := $(GL_SRC)/minicraft
INIT_BIN := $(GL_SRC)/init
# Static libSDL2.a the game links against. Listed as a prerequisite of
# $(GAME_BIN) so the game is re-linked whenever SDL2 is rebuilt; without it
# `make iso` would silently ship a game linked against a stale libSDL2.a
# (driver changes would never reach the ISO).
SDL2_LIB_A := $(ROOT)/local/sdl2/lib/libSDL2.a
IR_ROOT  := $(BUILDDIR)/initramfs-root
IR       := $(BUILDDIR)/initramfs.cpio.gz
VMLINUZ  := $(BUILDDIR)/kernel/vmlinuz
ISO      := $(PLATDIR)/minicraft-$(VERSION)-linux-uefi.iso

# Static Linux game: the same 72 game sources (no uefi shim), built against
# SDL2 + ALSA and linked statically so the initramfs is self-contained.
# -I/-L are emitted only when the directory is actually provisioned, so an
# empty value never yields a dangling -I/-L that swallows the next flag.
SDL2_I    := $(if $(SDL2_INC),-I$(SDL2_INC))
GL_CFLAGS := -O2 -std=gnu11 -fno-strict-aliasing -DUSE_SDL2 -DUSE_FB \
             -I$(SRC) $(SDL2_I)
GL_OBJS   := $(GAME_SRCS:$(SRC)/%.c=$(GL_SRC)/%.o)

.PHONY: all uefi game-linux initramfs kernel iso zip run run-efi clean
all: uefi

# Object build: out-of-tree, mirroring source/ under build/bare/.
$(BUILDDIR)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	@$(UEFI_CC) $(UEFI_CFLAGS) -c $< -o $@
	@echo "  CC  $*"

# The shim lives outside source/ (config/bare/uefi/): mirror it under
# build/bare/uefi/ so the .efi objects never mix with the game's.
$(BUILDDIR)/uefi/%.o: $(SHIM)/%.c
	@mkdir -p $(dir $@)
	@$(UEFI_CC) $(UEFI_CFLAGS) -c $< -o $@
	@echo "  CC  $*"

# The .efi: link the objects when a PE/COFF linker is available; otherwise
# the objects alone are the verifiable product (no lld/clang on this host).
uefi: $(OBJS)
	@if [ -z "$(UEFI_LINK)" ]; then \
	    echo "[bare] objects built and verified ($(words $(OBJS)) files);"; \
	    echo "[bare] no PE/COFF linker found (UEFI_PE empty) -- the .efi was not linked."; \
	    echo "[bare] install clang (ld.lld) to produce $(UEFI_BIN)."; \
	else \
	    echo "  LINK $(UEFI_BIN)"; \
	    mkdir -p $(PLATDIR); \
	    $(UEFI_LINK) $(OBJS) -o $(UEFI_BIN); \
	fi

zip:
	@if [ -f $(UEFI_BIN) ]; then \
	    $(PYTHON) $(ROOT)/config/mkzip.py $(PLATDIR) $(ROOT)/dist/$(ZIPNAME) \
	        minicraft_$(VERSION)_$(ZTAG); \
	else \
	    echo "[bare] no $(UEFI_BIN) to zip (link it first)."; \
	fi

# Boot the standalone .efi in QEMU under OVMF. The firmware provides a GOP
# (graphics) and a PS/2 SimpleTextIn; the .efi is exposed to the firmware as
# the default boot option on a FAT ESP. Phase 3 replaces this with the hybrid
# ISO (BIOS + UEFI boot menu).
run: uefi
	@if [ ! -f $(UEFI_BIN) ]; then \
	    echo "[bare] no .efi to boot (link it first) -- cannot continue." >&2; exit 1; \
	fi
	@if [ -z "$(QEMU)" ] || [ -z "$(OVMF_CODE)" ] || [ -z "$(OVMF_VARS)" ]; then \
	    echo "[bare] QEMU + OVMF not resolved by build.py; cannot boot." >&2; \
	    echo "[bare] install qemu-system and the OVMF firmware (e.g. the 'ovmf' package)." >&2; \
	    exit 1; \
	fi
	@ESP=$$(mktemp -d)/esp.img; dd if=/dev/zero of=$$ESP bs=1M count=32 status=none; \
	    if command -v mformat >/dev/null 2>&1; then \
	        mformat -i $$ESP -F :: && \
	        mmd -i $$ESP ::/EFI && mmd -i $$ESP ::/EFI/BOOT && \
	        mcopy -i $$ESP $(UEFI_BIN) ::/EFI/BOOT/BOOTX64.EFI; \
	    else \
	        echo "[bare] mtools (mformat/mmd/mcopy) not found; cannot stage the ESP." >&2; \
	        exit 1; \
	    fi; \
	    echo "[bare] booting in QEMU (OVMF, q35, PS/2 keyboard, std VGA)"; \
	    $(QEMU) -M q35 -m 512 -smp 1 \
	        -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	        -drive if=pflash,format=raw,file=$(OVMF_VARS) \
	        -drive format=raw,file=$$ESP,if=ide \
	        -vga std -boot menu=on -display gtk; \
	    rc=$$?; rm -rf $$(dirname $$ESP); exit $$rc

# --- phase 3: static Linux game ---------------------------------------------
# One out-of-tree rule; the objects live under build/bare/game-linux/ so they
# never collide with the freestanding UEFI objects.
$(GL_SRC)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(GL_CFLAGS) -c $< -o $@
	@echo "  CC  $*"

# The initramfs init (static) and the static game binary.
$(INIT_BIN): $(HERE)/iso/init.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -std=gnu11 -static -DMINICRAFT_BIN='"/usr/bin/minicraft"' $< -o $@
	@echo "  LD  $(INIT_BIN)"

$(GAME_BIN): $(GL_OBJS) $(SDL2_LIB_A)
	@mkdir -p $(dir $@)
	$(CC) -static $(GL_OBJS) $(SDL2_LIBS) $(ALSA_LIBS) -lm -lpthread -ldl -o $@
	@echo "  LD  $(GAME_BIN)"

game-linux: $(GAME_BIN)

# --- phase 3: initramfs ------------------------------------------------------
# A tiny rootfs: /init + /usr/bin/minicraft (both static). Packed with the
# stdlib cpio tool (no `cpio` binary needed).
$(IR): $(GAME_BIN) $(INIT_BIN)
	@rm -rf $(IR_ROOT)
	# /dev MUST exist in the initramfs: the initramfs root is not a block root,
	# so the kernel skips prepare_namespace() and never mounts devtmpfs for us;
	# the init mounts it on /dev, which needs /dev to exist as a mount point.
	@mkdir -p $(IR_ROOT)/usr/bin $(IR_ROOT)/dev
	@cp $(INIT_BIN) $(IR_ROOT)/init
	@cp $(GAME_BIN) $(IR_ROOT)/usr/bin/minicraft
	@chmod +x $(IR_ROOT)/init $(IR_ROOT)/usr/bin/minicraft
	$(PYTHON) $(ROOT)/config/bare/mkinitramfs.py build $(IR_ROOT) $(IR)
	$(PYTHON) $(ROOT)/config/bare/mkinitramfs.py check $(IR)
	# The kernel embeds a PLAIN cpio (CONFIG_INITRAMFS_SOURCE); mkinitramfs.py
	# only writes the gzipped one used by the ISO. Generate the plain archive
	# from the same tree so the embedded initramfs matches (and has /dev).
	@cd $(IR_ROOT) && find . -print0 | LC_ALL=C cpio -o -H newc --null --quiet > $(abspath $(BUILDDIR)/initramfs.cpio)

initramfs: $(IR)

# --- phase 3: minimal kernel -------------------------------------------------
# The kernel embeds the initramfs (CONFIG_INITRAMFS_SOURCE), so it MUST be
# built after the initramfs cpio exists. Depend on $(IR) to force that order;
# without it a clean build embeds a stale/empty cpio and the kernel panics with
# "VFS: Unable to mount root fs" (no /init).
$(VMLINUZ): $(IR)
	@if [ -z "$(KERNEL_SRC)" ] || [ ! -d "$(KERNEL_SRC)" ]; then \
	    echo "[bare] kernel source not provisioned (KERNEL_SRC empty/missing)."; \
	    echo "[bare] run config/bare/build.py (it downloads + unpacks the kernel)."; \
	    exit 1; \
	fi
	@sh $(ROOT)/config/bare/kernel.sh $(KERNEL_SRC) $(BUILDDIR)/kernel

kernel: $(VMLINUZ)

# --- phase 3: hybrid Limine ISO (BIOS + UEFI) --------------------------------
iso: kernel initramfs
	@if [ -z "$(XORRISO)" ]; then \
	    echo "[bare] xorriso not found; cannot assemble the ISO."; \
	    echo "[bare] install xorriso (your package manager) and re-run."; exit 1; \
	fi
	@if [ -z "$(LIMINE_DIR)" ] || [ ! -f "$(LIMINE_DIR)/limine-bios-cd.bin" ]; then \
	    echo "[bare] Limine images not provisioned (LIMINE_DIR empty/missing)."; \
	    echo "[bare] run config/bare/build.py (it downloads Limine v12.11.3)."; exit 1; \
	fi
	@rm -rf $(BUILDDIR)/iso
	@mkdir -p $(BUILDDIR)/iso/boot/limine
	@cp $(LIMINE_DIR)/limine-bios-cd.bin $(BUILDDIR)/iso/boot/limine/
	@cp $(LIMINE_DIR)/limine-uefi-cd.bin $(BUILDDIR)/iso/boot/limine/
	@cp $(LIMINE_DIR)/limine-bios.sys   $(BUILDDIR)/iso/boot/limine/
	@cp $(ROOT)/config/bare/limine.conf $(BUILDDIR)/iso/boot/limine/
	@cp $(VMLINUZ) $(BUILDDIR)/iso/boot/vmlinuz
	@cp $(IR) $(BUILDDIR)/iso/boot/initramfs.cpio.gz
	@if [ -f "$(UEFI_BIN)" ]; then \
	    cp $(UEFI_BIN) $(BUILDDIR)/iso/boot/minicraft.efi; \
	else \
	    echo "[bare] note: no $(UEFI_BIN); the ISO's UEFI-native entry is omitted."; \
	fi
	@mkdir -p $(PLATDIR)
	@echo "[bare] assembling $(ISO)"
	$(XORRISO) -as mkisofs -R -r -J \
	    -b boot/limine/limine-bios-cd.bin -no-emul-boot -boot-load-size 4 \
	    -boot-info-table \
	    --efi-boot boot/limine/limine-uefi-cd.bin -efi-boot-part --efi-boot-image \
	    --protective-msdos-label \
	    -V MINICRAFT -o $(ISO) $(BUILDDIR)/iso
	@echo "[bare] ISO ready: $(ISO)"

# Boot the hybrid ISO in QEMU. Default is the UEFI path (OVMF); pass BIOS=1
# for the SeaBIOS path (no OVMF needed).
run-iso: iso
	@if [ -z "$(QEMU)" ]; then \
	    echo "[bare] qemu-system not resolved by build.py; cannot boot."; exit 1; \
	fi
	@if [ "$(BIOS)" = "1" ]; then \
	    echo "[bare] booting the ISO in QEMU (SeaBIOS)"; \
	    $(QEMU) -M q35 -m 512 -boot d -cdrom $(ISO) \
	        -device ide-hd,bus=ide.0,drive=cd0 -drive id=cd0,if=none,media=cdrom,file=$(ISO) \
	        -audiodev pa.out=pa0 -display gtk; \
	else \
	    if [ -z "$(OVMF_CODE)" ] || [ -z "$(OVMF_VARS)" ]; then \
	        echo "[bare] OVMF not resolved by build.py; cannot boot the UEFI path." >&2; \
	        exit 1; \
	    fi; \
	    echo "[bare] booting the ISO in QEMU (OVMF, q35, HDA audio)"; \
	    $(QEMU) -M q35 -m 1024 -smp 1 -cdrom $(ISO) \
	        -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	        -drive if=pflash,format=raw,file=$(OVMF_VARS) \
	        -audiodev pa.out=pa0 -display gtk; \
	fi

# `run` boots the ISO (the phase-3 deliverable). The standalone-.efi boot is
# preserved as `run-efi`.
run: run-iso

# Boot the standalone .efi in QEMU under OVMF (phase-2 behaviour, kept).
run-efi: uefi
	@if [ ! -f $(UEFI_BIN) ]; then \
	    echo "[bare] no .efi to boot (link it first) -- cannot continue." >&2; exit 1; \
	fi
	@if [ -z "$(QEMU)" ] || [ -z "$(OVMF_CODE)" ] || [ -z "$(OVMF_VARS)" ]; then \
	    echo "[bare] QEMU + OVMF not resolved by build.py; cannot boot." >&2; exit 1; \
	fi
	@ESP=$$(mktemp -d)/esp.img; dd if=/dev/zero of=$$ESP bs=1M count=32 status=none; \
	    if command -v mformat >/dev/null 2>&1; then \
	        mformat -i $$ESP -F :: && \
	        mmd -i $$ESP ::/EFI && mmd -i $$ESP ::/EFI/BOOT && \
	        mcopy -i $$ESP $(UEFI_BIN) ::/EFI/BOOT/BOOTX64.EFI; \
	    else \
	        echo "[bare] mtools (mformat/mmd/mcopy) not found; cannot stage the ESP." >&2; \
	        exit 1; \
	    fi; \
	    echo "[bare] booting the .efi in QEMU (OVMF, q35, PS/2 keyboard, std VGA)"; \
	    $(QEMU) -M q35 -m 512 -smp 1 \
	        -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	        -drive if=pflash,format=raw,file=$(OVMF_VARS) \
	        -drive format=raw,file=$$ESP,if=ide \
	        -vga std -boot menu=on -display gtk; \
	    rc=$$?; rm -rf $$(dirname $$ESP); exit $$rc

clean:
	@rm -rf $(ROOT)/$(BUILDDIR) $(PLATDIR) $(ROOT)/dist/$(ZIPNAME)
