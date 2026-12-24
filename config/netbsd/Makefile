# =============================================================================
# config/netbsd/Makefile -- NetBSD platform build (see config/netbsd/build.py)
#
#   gmake -C config/netbsd            build the host variant + its zip
#   gmake -C config/netbsd run        run the variant for this host
#   gmake -C config/netbsd clean      remove the platform's build/ and dist/ output
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-netbsd.mk which this Makefile requires.
# =============================================================================

PLAT := netbsd

include ../platform.mk

netbsd-x64:
	$(call BUILD_VARIANT,netbsd-x64)
