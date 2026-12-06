# =============================================================================
#  Minicraft (SDL port) -- top-level Makefile
# =============================================================================
#
#  One target per platform (the "how" lives in config/<platform>/):
#
#    make            build for this machine (classic single-variant build)
#    make run        build for this machine, provisioning what is missing,
#                    and run the game
#    make linux      every Linux target       -> dist/minicraft_<v>_linux-*.zip
#    make win        every Windows target     -> dist/minicraft_<v>_win-*.zip
#    make mac        every macOS target       -> dist/minicraft_<v>_mac-*.zip
#    make freebsd    FreeBSD host target      -> dist/minicraft_<v>_freebsd-*.zip
#    make openbsd    OpenBSD host target      -> dist/minicraft_<v>_openbsd-*.zip
#    make netbsd     NetBSD host target       -> dist/minicraft_<v>_netbsd-*.zip
#    make bare       bootable Linux ISO       -> dist/minicraft_<v>_iso-any.zip
#                    (see config/bare/README.md; run `make bare-run` to boot
#                     the result in QEMU)
#    make clean      remove build/, dist/, local/ and every stray object
#    make assets     re-pack assets/icons.png and assets/*.wav into C
#    make vsconfig   generate .vscode/ config for THIS machine (Make >= 4.0)
#
#  The platform targets hand off to config/<platform>/build.py, which checks
#  the host (compiler, MSYS2, SDL, qemu, ...), downloads anything missing
#  into ./local, drives the per-variant builds through scripts/minicraft.mk and
#  packs one zip per target, then deletes ./local again. Options pass through
#  in EXTRA:
#
#      make linux EXTRA=--variants=linux-x64
#      make bare  EXTRA=--run --keep-local
#
#  Everything below the include is the classic single-variant build (make,
#  make SDL=1, make SDL=1 FB=1 DEBUG=1, CC=... cross builds, CI): the
#  machinery lives in scripts/minicraft.mk and behaves exactly as before.
# =============================================================================

PYTHON ?= python3
CONFIG_DIR = config

# The platform targets. build.py exits with a clear message when the host
# cannot (or may not) produce the platform in question.
.PHONY: linux win mac freebsd openbsd netbsd haiku serenity riscos freedos bare bare-run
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

# Build the bootable multi-arch Linux ISO and boot it in QEMU (config/bare).
bare-run:
	@$(PYTHON) $(CONFIG_DIR)/bare/build.py --run

# Build for THIS machine, provisioning what is missing, then run the game.
# The engine picks the platform from the host, so no target name needed.
run:
	@$(PYTHON) $(CONFIG_DIR)/build.py --run

# Wipe everything the platform builders produced. The included machinery
# owns the "clean" recipe (build/, OUT, stray objects); this prerequisite
# adds the platform-builder trees without overriding it.
.PHONY: clean-extra
clean: clean-extra
clean-extra:
	@rm -rfv dist local

# The compile machinery (single-variant engine). Its "run" target is
# suppressed: this file provides the provisioning-aware one above.
MINICRAFT_RUN_OVERRIDE = 1
include scripts/minicraft.mk
