# =============================================================================
# config/linux/Makefile -- Linux platform build (see config/linux/build.py)
#
#   make -C config/linux            build every buildable variant + its zip
#   make -C config/linux run        run the variant for this host
#   make -C config/linux clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves compilers and static SDL3, provisions ./local
# and writes local/env-linux.mk (this Makefile refuses to run without it).
# =============================================================================

PLAT := linux

include ../platform.mk

# One rule per variant; the work is shared (BUILD_VARIANT in platform.mk).
linux-x64:
	$(call BUILD_VARIANT,linux-x64)

linux-x86:
	$(call BUILD_VARIANT,linux-x86)

linux-arm64:
	$(call BUILD_VARIANT,linux-arm64)

linux-armv7:
	$(call BUILD_VARIANT,linux-armv7)

linux-riscv64:
	$(call BUILD_VARIANT,linux-riscv64)
