# =============================================================================
# config/platform.mk -- shared skeleton for the config/<platform>/Makefile
# files. A platform Makefile defines PLAT and one explicit rule per variant,
# then includes this file. The per-variant builds are driven through the root
# engine (scripts/minicraft.mk); everything toolchain/SDL related arrives in
# local/env-<platform>.mk, written by build.py.
# =============================================================================

PYTHON ?= python3
ROOT ?= ../..

MAJOR := $(shell sed -n 's/^#define MAJOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
MINOR := $(shell sed -n 's/^#define MINOR[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
PATCH := $(shell sed -n 's/^#define PATCH[[:space:]]*\([0-9]*\).*/\1/p' $(ROOT)/source/version.h)
VERSION := $(MAJOR).$(MINOR).$(PATCH)

# BUILDDIR / DISTDIR are relative to the repo root (they ride along in the
# per-variant sub-makes, which are -C'd there); PLATDIR is the same place
# seen from HERE (cwd = config/<plat>), for the zip / run / clean recipes.
BUILDDIR := build/$(PLAT)
DISTDIR := dist/$(PLAT)
PLATDIR := $(ROOT)/$(DISTDIR)

# The orchestrator (build.py) must have run first: it resolves compilers
# and SDL availability, provisions ./local and writes the env file.
ifeq ($(wildcard $(ROOT)/local/env-$(PLAT).mk),)
$(error run config/$(PLAT)/build.py first -- it resolves the toolchain and writes local/env-$(PLAT).mk)
endif
include $(ROOT)/local/env-$(PLAT).mk

.PHONY: all zip run clean
all: $(VARIANTS) zip

# The per-variant environment for the sub-make, as a prefix on the command
# line. Each piece is emitted only when the variant actually needs it, and
# each one PREPENDS to the shell's own variable - $${PATH}, $${PKG_CONFIG_PATH}
# - never to make's copy of it.
#
# That distinction is the whole point, so here is the failure it prevents.
#
# On MSYS2 the Python running build.py is a native Windows build (its ROOT is
# C:/msys64/...), so it starts make from a Windows environment: PATH is
# "C:\msys64\mingw64\bin;C:\msys64\usr\bin;...". When make is the MSYS one,
# the msys runtime hands that PATH to the shell already translated into
# /mingw64/bin:/usr/bin:..., and everything is fine. When make is a native
# build (mingw-w64-*-make lives in /mingw64/bin and that is what `which make`
# finds first), make's $(PATH) stays "C:\...;..." - the Windows form, with
# semicolons - while sh is still an MSYS binary that needs the POSIX form.
#
# So a recipe line writing PATH="$(PATH)" (which is what this file used to
# do, unconditionally, even for variants with nothing to prepend) handed an
# MSYS sh that Windows string, and sh splits PATH on ':'. It read
# "C:\msys64\usr\bin;C:\..." as the entries "C" and "\msys64\usr\bin;C" and
# so on, none of which exists, so the PATH held no usable directory at all.
# The first casualty is the sub-make itself, because a native make resolves
# the command name on the PATH given in its own environment:
#
#     [win] variant win-x64: system SDL3, cc: gcc
#     /usr/bin/sh: line 1: make: command not found
#     make[1]: *** [Makefile:17: win-x64] Error 127
#
# `make run` died with "make: command not found" on a machine where `make`
# obviously worked, because the one line that builds the environment for the
# sub-make destroyed PATH on its way there. Same story for PKG_CONFIG_PATH,
# which pkgconf (also an MSYS program) reads with ':' separators.
#
# Hence: prepend to what the shell already has, and emit nothing at all when
# there is nothing to add. The values themselves (V_<id>_PC / V_<id>_BIN)
# arrive in POSIX form from build.py, which converts them for MSYS2 hosts.
V_PC_ENV  = $(if $(strip $(V_$(1)_PC)),PKG_CONFIG_PATH="$(V_$(1)_PC)$${PKG_CONFIG_PATH:+:$${PKG_CONFIG_PATH}}" ,)$(if $(and $(strip $(V_$(1)_PC)),$(filter 1,$(V_$(1)_LOCAL_ONLY))),PKG_CONFIG_LIBDIR="$(V_$(1)_PC)" ,)
V_BIN_ENV = $(if $(strip $(V_$(1)_BIN)),PATH="$(V_$(1)_BIN)$${PATH:+:$${PATH}}",)

# Compiles one variant through the root engine: its own object tree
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

# One release zip per built variant: dist/minicraft_<v>_<variant>.zip
# containing top-level folder minicraft_<v>_<variant>/.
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
