# =============================================================================
#  Minicraft (SDL port) -- top-level Makefile
# =============================================================================
#
#  One target per platform. The details live in config/<platform>/.
#
#    make            build for this machine, one variant
#    make run        build for this machine, provision what is missing, run
#    make linux      all Linux targets       -> dist/minicraft_<v>_linux-*.zip
#    make win        all Windows targets     -> dist/minicraft_<v>_win-*.zip
#    make mac        all macOS targets       -> dist/minicraft_<v>_mac-*.zip
#    make freebsd    FreeBSD host target     -> dist/minicraft_<v>_freebsd-*.zip
#    make openbsd    OpenBSD host target     -> dist/minicraft_<v>_openbsd-*.zip
#    make netbsd     NetBSD host target      -> dist/minicraft_<v>_netbsd-*.zip
#    make bare       bootable Linux ISO       -> dist/minicraft_<v>_iso-any.zip
#                    (config/bare/README.md; make bare-run boots it in QEMU)
#    make r36s       R36S PortMaster port     -> dist/minicraft_<v>_r36s-arm64.zip
#                    (config/r36s/README.md)
#    make clean      remove build/, dist/, local/ and stray objects
#    make assets     re-pack assets/icons.png and assets/*.wav into C
#    make vsconfig   generate .vscode/ for this machine (Make >= 4.0)
#
#  The platform targets call config/<platform>/build.py, which checks the host
#  (compiler, MSYS2, SDL, qemu), downloads what is missing into ./local, drives
#  each variant through scripts/minicraft.mk, packs one zip per target and then
#  deletes ./local. Extra options go through EXTRA:
#
#      make linux EXTRA=--variants=linux-x64
#      make bare  EXTRA=--run --keep-local
#
#  Everything below the include is the single-variant build (make, make SDL=1,
#  make SDL=1 FB=1 DEBUG=1, CC=... cross builds, CI). The machinery is in
#  scripts/minicraft.mk.
# =============================================================================

PYTHON ?= python3
CONFIG_DIR = config

# Platform targets. build.py exits with a clear message when the host cannot
# or may not build the platform.
.PHONY: linux win mac freebsd openbsd netbsd haiku serenity riscos freedos bare bare-run r36s
linux:
	@$(PYTHON) $(CONFIG_DIR)/linux/build.py $(EXTRA)

win:
	@$(PYTHON) $(CONFIG_DIR)/win/build.py $(EXTRA)

mac:
	@$(PYTHON) $(CONFIG_DIR)/mac/build.py $(EXTRA)

freebsd:
	@$(PYTHON) $(CONFIG_DIR)/freebsd/build.py $(EXTRA)

openbsd:
	@$(PYTHON) $(CONFIG_DIR)/openbsd/build.py $(EXTRA)

netbsd:
	@$(PYTHON) $(CONFIG_DIR)/netbsd/build.py $(EXTRA)

haiku serenity riscos freedos:
	@$(PYTHON) $(CONFIG_DIR)/alternative.py $@ $(EXTRA)

bare:
	@$(PYTHON) $(CONFIG_DIR)/bare/build.py $(EXTRA)

# R36S handheld (ArkOS / dArkOS), packed as a PortMaster port.
r36s:
	@$(PYTHON) $(CONFIG_DIR)/r36s/build.py $(EXTRA)

# Build the ISO and boot it in QEMU (config/bare).
bare-run:
	@$(PYTHON) $(CONFIG_DIR)/bare/build.py --run

# Build for this machine, provisioning what is missing, then run the game.
# The platform is picked from the host, so no target name is needed.
run:
	@$(PYTHON) $(CONFIG_DIR)/build.py --run

# Remove what the platform builders produced. scripts/minicraft.mk owns the
# clean recipe (build/, OUT, stray objects); this adds dist/ and local/ to it.
.PHONY: clean-extra
clean: clean-extra
clean-extra:
	@rm -rfv dist local

# The build engine. Its run target is suppressed so the one above is used.
MINICRAFT_RUN_OVERRIDE = 1
include scripts/minicraft.mk
