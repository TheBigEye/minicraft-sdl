# =============================================================================
# config/bare/Makefile -- bootable multi-arch Linux ISO (BIOS + UEFI | i686 + x86_64)
#
#   make -C config/bare            build the hybrid multi-arch Linux ISO
#   make -C config/bare game-x86_64  build the static 64-bit game binary
#   make -C config/bare game-i686    build the static 32-bit game binary
#   make -C config/bare initramfs    pack the shared initramfs (init + both games)
#   make -C config/bare kernels      build both x86_64 and i686 minimal kernels
#   make -C config/bare iso          assemble the hybrid Limine ISO
#   make -C config/bare zip          pack dist/bare into the release zip
#   make -C config/bare run          boot the ISO in QEMU (BIOS=1, ARCH=i686)
#   make -C config/bare clean        wipe the platform's build/ and dist/ bits
#
# Run config/bare/build.py first: it resolves both toolchains (x86_64 + i686),
# provisions static ALSA + SDL2 for both architectures, Limine and the Linux
# kernel source, and writes local/env-bare.mk.
# =============================================================================

PYTHON ?= python3
ROOT   ?= ../..

MAJOR   := $(shell sed -n 's/^#define MAJOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
MINOR   := $(shell sed -n 's/^#define MINOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
PATCH   := $(shell sed -n 's/^#define PATCH[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
VERSION := $(MAJOR).$(MINOR).$(PATCH)

ZTAG     := iso-any
BUILDDIR := $(ROOT)/build/bare
DISTDIR  := $(ROOT)/dist/bare
PLATDIR  := $(DISTDIR)
ZIPNAME  := minicraft_$(VERSION)_$(ZTAG).zip

SRC  := $(ROOT)/source
HERE := $(ROOT)/config/bare

# The orchestrator (build.py) must have run first.
ifeq ($(wildcard $(ROOT)/local/env-bare.mk),)
$(error run config/bare/build.py first -- it resolves toolchains and writes local/env-bare.mk)
endif
include $(ROOT)/local/env-bare.mk

# Every .c under source/ (the game itself is untouched; init lives in iso/).
GAME_SRCS := $(shell find $(SRC) -name '*.c' | sort)

# Resolved by config/bare/build.py into local/env-bare.mk.
CC_X86_64        ?= gcc
CC_I686          ?= gcc -m32
KERNEL_CC_X86_64 ?=
KERNEL_CC_I686   ?=
SDL2_INC_X86_64  ?=
SDL2_LIBS_X86_64 ?=
ALSA_LIBS_X86_64 ?=
SDL2_LIB_A_64    ?=
SDL2_INC_I686    ?=
SDL2_LIBS_I686   ?=
ALSA_LIBS_I686   ?=
SDL2_LIB_A_32    ?=
ALSA_SHARE       ?=
KERNEL_SRC       ?=
LIMINE_DIR       ?=
LIMINE_TOOL      ?=
XORRISO          ?= $(shell command -v xorriso 2>/dev/null)
QEMU_X86_64      ?=
QEMU_I386        ?=
OVMF_CODE        ?=
OVMF_VARS        ?=

GL64_DIR  := $(BUILDDIR)/game-x86_64
GL32_DIR  := $(BUILDDIR)/game-i686
GAME64    := $(GL64_DIR)/minicraft
GAME32    := $(GL32_DIR)/minicraft
INIT_BIN  := $(BUILDDIR)/init
IR_ROOT   := $(BUILDDIR)/initramfs-root
IR        := $(BUILDDIR)/initramfs.cpio.gz
VMLINUZ64 := $(BUILDDIR)/kernel/vmlinuz-x86-64
VMLINUZ32 := $(BUILDDIR)/kernel/vmlinuz-ia-32
ISO       := $(PLATDIR)/minicraft-$(VERSION)-linux.iso

SDL2_I64  := $(if $(SDL2_INC_X86_64),-I$(SDL2_INC_X86_64))
SDL2_I32  := $(if $(SDL2_INC_I686),-I$(SDL2_INC_I686))
GL64_CFLAGS := -O2 -std=gnu11 -fno-strict-aliasing -DUSE_SDL2 -DUSE_FB \
               -I$(SRC) $(SDL2_I64)
GL32_CFLAGS := -O2 -std=gnu11 -fno-strict-aliasing -DUSE_SDL2 -DUSE_FB \
               -I$(SRC) $(SDL2_I32)
GL64_OBJS := $(GAME_SRCS:$(SRC)/%.c=$(GL64_DIR)/%.o)
GL32_OBJS := $(GAME_SRCS:$(SRC)/%.c=$(GL32_DIR)/%.o)

.PHONY: all game-x86_64 game-i686 init initramfs kernel-x86_64 kernel-i686 kernels iso zip run clean
all: iso

# --- static Linux game: x86_64 (64-bit) --------------------------------------
$(GL64_DIR)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	@$(CC_X86_64) $(GL64_CFLAGS) -c $< -o $@
	@echo "  CC64 $*"

$(GAME64): $(GL64_OBJS) $(SDL2_LIB_A_64)
	@mkdir -p $(dir $@)
	$(CC_X86_64) -static -s $(GL64_OBJS) $(SDL2_LIBS_X86_64) $(ALSA_LIBS_X86_64) -lm -lpthread -ldl -o $@
	@echo "  LD64 $(GAME64)"

game-x86_64: $(GAME64)

# --- static Linux game: i686 (32-bit) ----------------------------------------
$(GL32_DIR)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	@$(CC_I686) $(GL32_CFLAGS) -c $< -o $@
	@echo "  CC32 $*"

$(GAME32): $(GL32_OBJS) $(SDL2_LIB_A_32)
	@mkdir -p $(dir $@)
	$(CC_I686) -static -s $(GL32_OBJS) $(SDL2_LIBS_I686) $(ALSA_LIBS_I686) -lm -lpthread -ldl -o $@
	@echo "  LD32 $(GAME32)"

game-i686: $(GAME32)

# --- shared initramfs init (32-bit i686 static: runs on both kernels) --------
$(INIT_BIN): $(HERE)/iso/init.c
	@mkdir -p $(dir $@)
	$(CC_I686) -O2 -std=gnu11 -Wall -Wextra -Werror -static -s \
	    -DMINICRAFT_BIN_64='"/usr/bin/minicraft-x86_64"' \
	    -DMINICRAFT_BIN_32='"/usr/bin/minicraft-i686"' \
	    $< -o $@
	@echo "  LD32 $(INIT_BIN)"

init: $(INIT_BIN)

# --- shared initramfs (init + both game binaries + ALSA config) --------------
$(IR): $(GAME64) $(GAME32) $(INIT_BIN)
	@rm -rf $(IR_ROOT)
	@mkdir -p $(IR_ROOT)/usr/bin $(IR_ROOT)/etc $(IR_ROOT)/dev $(IR_ROOT)/proc $(IR_ROOT)/sys
	@cp $(INIT_BIN) $(IR_ROOT)/init
	@cp $(GAME64) $(IR_ROOT)/usr/bin/minicraft-x86_64
	@cp $(GAME32) $(IR_ROOT)/usr/bin/minicraft-i686
	@chmod +x $(IR_ROOT)/init $(IR_ROOT)/usr/bin/minicraft-x86_64 $(IR_ROOT)/usr/bin/minicraft-i686
	@if [ -n "$(ALSA_SHARE)" ] && [ -d "$(ALSA_SHARE)" ]; then \
	    mkdir -p $(IR_ROOT)/usr/share/alsa; \
	    cp -r $(ALSA_SHARE)/. $(IR_ROOT)/usr/share/alsa/; \
	fi
	@printf 'pcm.!default {\n    type plug\n    slave.pcm "hw:0,0"\n}\nctl.!default {\n    type hw\n    card 0\n}\n' > $(IR_ROOT)/etc/asound.conf
	$(PYTHON) $(ROOT)/config/bare/mkinitramfs.py build $(IR_ROOT) $(IR)
	$(PYTHON) $(ROOT)/config/bare/mkinitramfs.py check $(IR)

initramfs: $(IR)

# --- minimal Linux kernels (x86_64 and i686) ---------------------------------
$(VMLINUZ64):
	@if [ -z "$(KERNEL_SRC)" ] || [ ! -d "$(KERNEL_SRC)" ]; then \
	    echo "[bare] kernel source not provisioned (KERNEL_SRC empty/missing)." >&2; \
	    echo "[bare] run config/bare/build.py first." >&2; exit 1; \
	fi
	@ARCH=x86_64 CROSS_COMPILE="$(KERNEL_CC_X86_64)" \
	    sh $(ROOT)/config/bare/kernel.sh $(KERNEL_SRC) $(BUILDDIR)/kernel

$(VMLINUZ32):
	@if [ -z "$(KERNEL_SRC)" ] || [ ! -d "$(KERNEL_SRC)" ]; then \
	    echo "[bare] kernel source not provisioned (KERNEL_SRC empty/missing)." >&2; \
	    echo "[bare] run config/bare/build.py first." >&2; exit 1; \
	fi
	@ARCH=i386 CROSS_COMPILE="$(KERNEL_CC_I686)" \
	    sh $(ROOT)/config/bare/kernel.sh $(KERNEL_SRC) $(BUILDDIR)/kernel

kernel-x86_64: $(VMLINUZ64)
kernel-i686: $(VMLINUZ32)
kernels: $(VMLINUZ64) $(VMLINUZ32)

# --- hybrid Limine ISO (BIOS + UEFI x64 + UEFI IA-32, CD + USB) --------------
iso: kernels initramfs
	@if [ -z "$(XORRISO)" ]; then \
	    echo "[bare] xorriso not found; cannot assemble the ISO." >&2; \
	    echo "[bare] install xorriso and re-run." >&2; exit 1; \
	fi
	@if [ -z "$(LIMINE_DIR)" ] || [ ! -f "$(LIMINE_DIR)/limine-bios-cd.bin" ]; then \
	    echo "[bare] Limine images not provisioned (LIMINE_DIR empty/missing)." >&2; \
	    echo "[bare] run config/bare/build.py first." >&2; exit 1; \
	fi
	@rm -rf $(BUILDDIR)/iso
	@mkdir -p $(BUILDDIR)/iso/boot/limine $(BUILDDIR)/iso/EFI/BOOT
	@cp $(LIMINE_DIR)/limine-bios-cd.bin $(BUILDDIR)/iso/boot/limine/
	@cp $(LIMINE_DIR)/limine-uefi-cd.bin $(BUILDDIR)/iso/boot/limine/
	@cp $(LIMINE_DIR)/limine-bios.sys    $(BUILDDIR)/iso/boot/limine/
	@if [ -f "$(LIMINE_DIR)/BOOTX64.EFI" ]; then \
	    cp $(LIMINE_DIR)/BOOTX64.EFI $(BUILDDIR)/iso/EFI/BOOT/; \
	fi
	@if [ -f "$(LIMINE_DIR)/BOOTIA32.EFI" ]; then \
	    cp $(LIMINE_DIR)/BOOTIA32.EFI $(BUILDDIR)/iso/EFI/BOOT/; \
	fi
	@cp $(ROOT)/config/bare/limine.conf $(BUILDDIR)/iso/boot/limine/
	@cp $(VMLINUZ64) $(BUILDDIR)/iso/boot/vmlinuz-x86-64
	@cp $(VMLINUZ32) $(BUILDDIR)/iso/boot/vmlinuz-ia-32
	@cp $(IR) $(BUILDDIR)/iso/boot/initramfs.cpio.gz
	@mkdir -p $(PLATDIR)
	@echo "[bare] assembling $(ISO)"
	$(XORRISO) -as mkisofs -R -r -J \
	    -b boot/limine/limine-bios-cd.bin -no-emul-boot -boot-load-size 4 \
	    -boot-info-table -hfsplus -apm-block-size 2048 \
	    --efi-boot boot/limine/limine-uefi-cd.bin -efi-boot-part --efi-boot-image \
	    --protective-msdos-label \
	    -V MINICRAFT -o $(ISO) $(BUILDDIR)/iso
	@if [ -n "$(LIMINE_TOOL)" ] && [ -x "$(LIMINE_TOOL)" ]; then \
	    echo "[bare] installing hybrid BIOS MBR via limine bios-install"; \
	    $(LIMINE_TOOL) bios-install $(ISO); \
	fi
	@echo "[bare] ISO ready: $(ISO)"

zip:
	@if [ -f $(ISO) ]; then \
	    if [ -f $(ROOT)/LICENSE ]; then cp $(ROOT)/LICENSE $(PLATDIR)/LICENSE; fi; \
	    $(PYTHON) $(ROOT)/config/mkzip.py $(PLATDIR) $(ROOT)/dist/$(ZIPNAME) \
	        minicraft_$(VERSION)_$(ZTAG); \
	else \
	    echo "[bare] no $(ISO) to zip (build it first)." >&2; exit 1; \
	fi

# Boot the hybrid ISO in QEMU.
#   make -C config/bare run              x86_64 (UEFI/OVMF if present, else BIOS)
#   BIOS=1 make -C config/bare run       x86_64 under SeaBIOS
#   ARCH=i686 make -C config/bare run    32-bit i686 CPU under SeaBIOS
run: iso
	@if [ "$(ARCH)" = "i686" ]; then \
	    if [ -z "$(QEMU_I386)" ]; then \
	        echo "[bare] qemu-system-i386 not found." >&2; exit 1; \
	    fi; \
	    echo "[bare] booting ISO in QEMU (i686 32-bit, SeaBIOS, std VGA, AC'97)"; \
	    $(QEMU_I386) -m 512 -cdrom $(ISO) -vga std \
	        -device AC97 -display gtk; \
	else \
	    if [ -z "$(QEMU_X86_64)" ]; then \
	        echo "[bare] qemu-system-x86_64 not found." >&2; exit 1; \
	    fi; \
	    if [ "$(BIOS)" = "1" ] || [ -z "$(OVMF_CODE)" ] || [ -z "$(OVMF_VARS)" ]; then \
	        echo "[bare] booting ISO in QEMU (x86_64, SeaBIOS, std VGA, HDA)"; \
	        $(QEMU_X86_64) -M q35 -m 512 -cdrom $(ISO) -vga std \
	            -device intel-hda -device hda-duplex -display gtk; \
	    else \
	        echo "[bare] booting ISO in QEMU (x86_64, OVMF UEFI, std VGA, HDA)"; \
	        $(QEMU_X86_64) -M q35 -m 512 -cdrom $(ISO) -vga std \
	            -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	            -drive if=pflash,format=raw,file=$(OVMF_VARS) \
	            -device intel-hda -device hda-duplex -display gtk; \
	    fi; \
	fi

clean:
	@rm -rf $(BUILDDIR) $(PLATDIR) $(ROOT)/dist/$(ZIPNAME)
