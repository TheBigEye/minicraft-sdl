# =============================================================================
# config/openbsd/Makefile -- OpenBSD platform build (see config/openbsd/build.py)
#
#   gmake -C config/openbsd            build the host variant + its zip
#   gmake -C config/openbsd run        run the variant for this host
#   gmake -C config/openbsd clean      remove the platform's build/ and dist/ output
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-openbsd.mk which this Makefile requires.
# =============================================================================

PLAT := openbsd

include ../platform.mk

openbsd-x64:
	$(call BUILD_VARIANT,openbsd-x64)

openbsd-arm64:
	$(call BUILD_VARIANT,openbsd-arm64)
