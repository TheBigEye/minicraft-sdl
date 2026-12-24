# =============================================================================
# config/r36s/Makefile -- R36S PortMaster port: compile and package
#
# Run it through config/r36s/build.py (or `make r36s`), which provisions the
# cross compiler and SDL2 and writes local/env-r36s.mk.
#
# DOS_VIEWPORT is the renderer's existing letterboxing path. The console's
# KMSDRM driver gives a 640x480 window whatever size was asked for, and this
# fits the 288x192 picture inside it (640x426) instead of cropping it.
# =============================================================================

ROOT := ../..
PYTHON ?= python3

ifeq ($(wildcard $(ROOT)/local/env-r36s.mk),)
$(error missing local/env-r36s.mk: run `make r36s` from the repository root)
endif
include $(ROOT)/local/env-r36s.mk

OUTDIR := dist/r36s/r36s-arm64
BINARY := $(OUTDIR)/minicraft.aarch64

.PHONY: all game package clean
all: package

# OS=Linux and the SDL2_* overrides stop minicraft.mk from probing the host.
game:
	@mkdir -p $(ROOT)/$(OUTDIR)
	@CFLAGS="-DDOS_VIEWPORT" LDFLAGS="" LINK_FLAGS="-s" $(MAKE) -C $(ROOT) \
		OS=Linux CC="$(R36S_CC)" SDL=2 \
		SDL2_FOUND=yes \
		SDL2_CFLAGS="-I$(R36S_SDL2)/include -D_REENTRANT" \
		SDL2_LIBS="-L$(R36S_SDL2)/lib -lSDL2" \
		BUILD_DIR=build/r36s/r36s-arm64 OUT=$(BINARY)

package: game
	@$(PYTHON) package.py --binary $(ROOT)/$(BINARY) --glibc $(R36S_GLIBC) $(if $(NOZIP),--no-zip)

clean:
	@rm -rf $(ROOT)/build/r36s $(ROOT)/dist/r36s
