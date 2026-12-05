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
	    $(if $(filter 1,$(V_$(1)_LOCAL_ONLY)),PKG_CONFIG_LIBDIR="$(V_$(1)_PC)") \
	    PKG_CONFIG_PATH="$(if $(V_$(1)_PC),$(V_$(1)_PC)$(if $(PKG_CONFIG_PATH),:$(PKG_CONFIG_PATH)),$(PKG_CONFIG_PATH))" \
	    PATH="$(if $(V_$(1)_BIN),$(V_$(1)_BIN):)$(PATH)" \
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
