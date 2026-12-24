# =============================================================================
# config/platform.mk -- shared skeleton for the config/<platform>/Makefile
# files. A platform Makefile defines PLAT and one rule per variant, then
# includes this file. Variants are built through scripts/minicraft.mk, and the
# toolchain and SDL paths arrive in local/env-<platform>.mk, written by
# build.py.
# =============================================================================

PYTHON ?= python3
ROOT ?= ../..

MAJOR := $(shell sed -n 's/^#define MAJOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
MINOR := $(shell sed -n 's/^#define MINOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
PATCH := $(shell sed -n 's/^#define PATCH[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
VERSION := $(MAJOR).$(MINOR).$(PATCH)

# BUILDDIR and DISTDIR are relative to the repo root, since the per-variant
# sub-makes run there. PLATDIR is the same path seen from here
# (cwd = config/<plat>), for the zip, run and clean recipes.
BUILDDIR := build/$(PLAT)
DISTDIR := dist/$(PLAT)
PLATDIR := $(ROOT)/$(DISTDIR)

# build.py must run first: it resolves compilers and SDL, provisions ./local
# and writes the env file.
ifeq ($(wildcard $(ROOT)/local/env-$(PLAT).mk),)
$(error run config/$(PLAT)/build.py first -- it resolves the toolchain and writes local/env-$(PLAT).mk)
endif
include $(ROOT)/local/env-$(PLAT).mk

.PHONY: all zip run clean
all: $(VARIANTS) zip

# Per-variant environment for the sub-make, as a prefix on the command line.
# Each piece is emitted only when the variant needs it, and each one prepends
# to the shell's own variable ($${PATH}, $${PKG_CONFIG_PATH}), never to make's
# copy of it.
#
# On MSYS2 build.py is a native Windows build, so it starts make with a Windows
# PATH ("C:\msys64\mingw64\bin;..."). The MSYS runtime translates that for an
# MSYS make, but a native mingw-w64 make keeps the Windows form with semicolons
# while sh still needs the POSIX form. A recipe writing PATH="$(PATH)" handed
# sh that string, sh split it on ':', and no entry was a real directory:
#
#     [win] variant win-x64: system SDL3, cc: gcc
#     /usr/bin/sh: line 1: make: command not found
#
# PKG_CONFIG_PATH has the same problem, since pkgconf reads it with ':'
# separators. So prepend to what the shell already has and emit nothing when
# there is nothing to add. build.py delivers V_<id>_PC and V_<id>_BIN in POSIX
# form for MSYS2 hosts.
V_PC_ENV  = $(if $(strip $(V_$(1)_PC)),PKG_CONFIG_PATH="$(V_$(1)_PC)$${PKG_CONFIG_PATH:+:$${PKG_CONFIG_PATH}}" ,)$(if $(and $(strip $(V_$(1)_PC)),$(filter 1,$(V_$(1)_LOCAL_ONLY))),PKG_CONFIG_LIBDIR="$(V_$(1)_PC)" ,)
V_BIN_ENV = $(if $(strip $(V_$(1)_BIN)),PATH="$(V_$(1)_BIN)$${PATH:+:$${PATH}}",)

# Compile one variant through the root engine, into its own object tree
# (build/<plat>/<variant>) and its own binary (dist/<plat>/<variant>/).
# Skipped variants (no toolchain, not selected) are reported and passed.
define BUILD_VARIANT
	@echo "================================================================"
	@echo "[$(PLAT)] variant $(1): $(V_$(1)_NOTE), cc: $(V_$(1)_CC)"
	@if [ "$(strip $(V_$(1)_SKIP))" = "1" ]; then \
	    echo "[$(PLAT)] skipping $(1): $(V_$(1)_SKIP_HINT)"; \
	else \
	    mkdir -p $(PLATDIR)/$(1); \
	    $(call V_PC_ENV,$(1)) $(call V_BIN_ENV,$(1)) \
	    $(MAKE) -C $(ROOT) CC="$(V_$(1)_CC)" SDL=$(V_$(1)_SDL) $(V_$(1)_ARGS) \
	        BUILD_DIR=$(BUILDDIR)/$(1) \
	        OUT=$(DISTDIR)/$(1)/minicraft$(V_$(1)_EXT); \
	fi
endef

# One zip per built variant: dist/minicraft_<v>_<variant>.zip, holding the
# folder minicraft_<v>_<variant>/ at its root.
zip:
	@if [ "$(NOZIP)" = "1" ]; then \
	    echo "[$(PLAT)] skipping zips (NOZIP=1)"; \
	else \
	    for v in $(VARIANTS); do \
	        if [ -d "$(PLATDIR)/$$v" ] && [ -n "$$(ls -A "$(PLATDIR)/$$v" 2>/dev/null)" ]; then \
	            $(PYTHON) $(ROOT)/config/mkzip.py "$(PLATDIR)/$$v" \
	                "$(ROOT)/dist/minicraft_$(VERSION)_$$v.zip" \
	                "minicraft_$(VERSION)_$$v"; \
	        fi; \
	    done; \
	fi

# Run the variant for this host (the engine records it as HOST_VARIANT).
run:
	@if [ -z "$(HOST_VARIANT)" ] || [ "$(strip $(V_$(HOST_VARIANT)_SKIP))" = "1" ]; then \
	    echo "no runnable variant for this host (see local/env-$(PLAT).mk)" >&2; \
	    exit 1; \
	fi
	@echo "[$(PLAT)] running $(PLATDIR)/$(HOST_VARIANT)/minicraft$(V_$(HOST_VARIANT)_EXT)"
	@$(PLATDIR)/$(HOST_VARIANT)/minicraft$(V_$(HOST_VARIANT)_EXT)

clean:
	@rm -rf $(ROOT)/$(BUILDDIR) $(PLATDIR) $(foreach v,$(VARIANTS),$(ROOT)/dist/minicraft_$(VERSION)_$(v).zip)
