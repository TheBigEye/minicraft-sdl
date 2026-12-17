# =============================================================================
# config/freebsd/Makefile -- FreeBSD platform build (see config/freebsd/build.py)
#
#   gmake -C config/freebsd            build the host variant + its zip
#   gmake -C config/freebsd run        run the variant for this host
#   gmake -C config/freebsd clean      remove the platform's build/ and dist/ output
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-freebsd.mk which this Makefile requires.
# =============================================================================

PLAT := freebsd

include ../platform.mk

freebsd-x64:
	$(call BUILD_VARIANT,freebsd-x64)

freebsd-arm64:
	$(call BUILD_VARIANT,freebsd-arm64)
