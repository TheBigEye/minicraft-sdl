# =============================================================================
# config/mac/Makefile -- macOS platform build (see config/mac/build.py)
#
#   make -C config/mac            build every buildable variant + its zip
#   make -C config/mac run        run the built game (on macOS)
#   make -C config/mac clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves cc + SDL3 (Homebrew or local/ build) and
# writes local/env-mac.mk.
# =============================================================================

PLAT := mac

include ../platform.mk

mac-arm64:
	$(call BUILD_VARIANT,mac-arm64)
