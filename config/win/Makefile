# =============================================================================
# config/win/Makefile -- Windows platform build (see config/win/build.py)
#
#   make -C config/win            build every buildable variant + its zip
#   make -C config/win run        run the variant for this MSYS2 shell
#   make -C config/win clean      remove the platform's build/ and dist/ output
#
# Run build.py first: it resolves compilers (MSYS2 or mingw-w64/llvm-mingw
# cross) and SDL3, provisions ./local and writes local/env-win.mk.
# =============================================================================

PLAT := win

include ../platform.mk

win-x64:
	$(call BUILD_VARIANT,win-x64)

win-x86:
	$(call BUILD_VARIANT,win-x86)

win-arm64:
	$(call BUILD_VARIANT,win-arm64)
