# =============================================================================
# config/win/Makefile -- Windows platform build (see config/win/build.py)
#
#   make -C config/win            build every buildable variant + the zip
#   make -C config/win run        run the variant for this MSYS2 shell
#   make -C config/win clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves compilers (MSYS2 or mingw-w64 cross) and
# SDL, provisions ./local and writes local/env-win.mk.
# =============================================================================

PLAT := win
ZTAG := exe

include ../platform.mk

ucrt64-sdl2:
	$(call BUILD_VARIANT,ucrt64-sdl2)

ucrt64-sdl1:
	$(call BUILD_VARIANT,ucrt64-sdl1)

ucrt64-sdl3:
	$(call BUILD_VARIANT,ucrt64-sdl3)

mingw32-sdl2:
	$(call BUILD_VARIANT,mingw32-sdl2)

mingw32-sdl1:
	$(call BUILD_VARIANT,mingw32-sdl1)

mingw32-sdl3:
	$(call BUILD_VARIANT,mingw32-sdl3)
