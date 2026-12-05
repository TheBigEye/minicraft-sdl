# =============================================================================
# config/netbsd/Makefile -- NetBSD platform build (see config/netbsd/build.py)
#
#   gmake -C config/netbsd            build the host variant + its zip
#   gmake -C config/netbsd run        run the variant for this host
#   gmake -C config/netbsd clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-netbsd.mk (this Makefile refuses to run without it).
# =============================================================================

PLAT := netbsd

include ../platform.mk

netbsd-x64:
	$(call BUILD_VARIANT,netbsd-x64)
