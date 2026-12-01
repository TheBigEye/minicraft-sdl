# =============================================================================
# config/linux/Makefile -- Linux platform build (see config/linux/build.py)
#
#   make -C config/linux            build every buildable variant + the zip
#   make -C config/linux run        run the variant for this host
#   make -C config/linux clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves compilers and SDL, provisions ./local and
# writes local/env-linux.mk (this Makefile refuses to run without it).
# =============================================================================

PLAT := linux
ZTAG := elf

include ../platform.mk

# One rule per variant; the work is shared (BUILD_VARIANT in platform.mk).
glibc-sdl3:
	$(call BUILD_VARIANT,glibc-sdl3)

glibc-sdl2:
	$(call BUILD_VARIANT,glibc-sdl2)

glibc-sdl1:
	$(call BUILD_VARIANT,glibc-sdl1)

i686-sdl3:
	$(call BUILD_VARIANT,i686-sdl3)

i686-sdl2:
	$(call BUILD_VARIANT,i686-sdl2)

i686-sdl1:
	$(call BUILD_VARIANT,i686-sdl1)
