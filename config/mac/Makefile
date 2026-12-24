# =============================================================================
# config/mac/Makefile -- macOS platform build (see config/mac/build.py)
#
#   make -C config/mac            build every buildable variant + its zip
#   make -C config/mac run        run the built game (on macOS)
#   make -C config/mac clean      remove the platform's build/ and dist/ output
#
# Run build.py first: it provisions static SDL3 per architecture into local/
# and writes local/env-mac.mk.
# =============================================================================

PLAT := mac

include ../platform.mk

mac-arm64:
	$(call BUILD_VARIANT,mac-arm64)

mac-intel:
	$(call BUILD_VARIANT,mac-intel)
