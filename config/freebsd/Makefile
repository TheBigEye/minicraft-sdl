# =============================================================================
# config/freebsd/Makefile -- FreeBSD platform build (see config/freebsd/build.py)
#
#   gmake -C config/freebsd            build the host variant + its zip
#   gmake -C config/freebsd run        run the variant for this host
#   gmake -C config/freebsd clean      wipe the platform's build/ and dist/ bits
#
# Run build.py first: it resolves the toolchain and SDL3 and writes
# local/env-freebsd.mk (this Makefile refuses to run without it).
# =============================================================================

PLAT := freebsd

include ../platform.mk

freebsd-x64:
	$(call BUILD_VARIANT,freebsd-x64)

freebsd-arm64:
	$(call BUILD_VARIANT,freebsd-arm64)
