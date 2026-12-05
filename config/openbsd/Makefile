# =============================================================================
# config/openbsd/Makefile -- OpenBSD platform build (see config/openbsd/build.py)
#
#   gmake -C config/openbsd            build the host variant + its zip
#   gmake -C config/openbsd run        run the variant for this host
#   gmake -C config/openbsd clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-openbsd.mk (this Makefile refuses to run without it).
# =============================================================================

PLAT := openbsd

include ../platform.mk

openbsd-x64:
	$(call BUILD_VARIANT,openbsd-x64)

openbsd-arm64:
	$(call BUILD_VARIANT,openbsd-arm64)
