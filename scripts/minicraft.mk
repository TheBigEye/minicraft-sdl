# =============================================================================
#  Minicraft (SDL port): single-variant build engine
# =============================================================================
# Builds the game against SDL 1.2, SDL 2 or SDL 3, on Windows (MinGW) and on
# Unix-like systems (Linux, macOS, BSDs). Plain GNU Make. The vsconfig target
# also needs GNU Make 4.0 or newer.
#
# The top-level Makefile includes this file for classic single-variant builds
# (make, make SDL=1, CI). config/<platform>/Makefile drives it once per release
# variant and passes the resolved toolchain and paths as make variables: CC,
# SDL, FB, BUILD_DIR, OUT, PKG_CONFIG_PATH, PATH.
#
# Targets
#   all       (default) build ./game (game.exe on Windows)
#   run       build, then run the game
#   clean     remove object files and the executable
#   assets    re-pack assets/icons.png and assets/*.wav into C sources
#   vsconfig  generate .vscode/ config for this machine (Make 4.0+)
#
# Options (make VAR=value, or export VAR=value)
#   SDL=1|2|3  pin one SDL version. Unset or SDL=auto takes the newest installed
#              version, trying 3, then 2, then 1. A pinned version that is
#              missing is an error, never a fallback.
#   FB=1       prefer the framebuffer video driver (fbcon on SDL1, KMSDRM on
#              SDL2/3). Linux only.
#   NO_AUDIO=1 build without audio, for targets without sound.
#   DEBUG=1    -g -O0 and LOG=4; this is the build vsconfig debugs.
#   WERROR=0   drop -Werror, for old or unusual toolchains.
#   LOG=0..4   0 silent, 1 errors, 2 warnings, 3 info, 4 trace. Default 2, or
#              4 when DEBUG=1.
#   CC=...     cross-compile, e.g. CC=riscv64-linux-gnu-gcc make SDL=1 FB=1
#   PYTHON=... interpreter for the asset packers (default python3)
#   BUILD_DIR= object directory, default build/, mirroring source/. Empty keeps
#              the legacy in-tree layout.
#   OUT=       executable path, default ./game or ./game.exe
#
# Examples
#   make                                newest SDL installed
#   make SDL=3 FB=1                     SDL3 and framebuffer (Linux)
#   make SDL=1 NO_AUDIO=1               SDL 1.2 without audio (embedded)
#   make SDL=1 DEBUG=1                  SDL 1.2 debug build
#   make vsconfig SDL=1                 VS Code config for the SDL 1.2 build
#   CC=riscv64-linux-gnu-gcc make SDL=1 FB=1
#   Windows (MSYS2):  make SDL=1 | make SDL=2 | make SDL=3
#   macOS:            brew install sdl3 && make SDL=3
#
# Assets
#   scripts/spritesheet2c.py turns assets/icons.png into source/extern/
#   icons_data.c and .h, with the original Java SpriteSheet formula
#   (blue channel / 64).
#   scripts/sound2c.py turns assets/*.wav into source/extern/sound_data.c as
#   mono 16-bit 44100 Hz arrays, played by the mixer in source/sound/sound.c.
#   The generated files are committed, so python3 is only needed when the
#   assets change.
#
# Test hooks (source/, off by default)
#   CFLAGS="-DLEVELGENTEST -DGODMODE" make
#   Defines: LEVELGENTEST, TEST_SHOWPORTALPOS, TEST_INVENTORY, GODMODE.
#
# File layout
#   01 defaults and housekeeping     07 sources and objects
#   02 SDL detection                 08 asset packing
#   03 SDL flags per version         09 build rules
#   04 version selection             10 targets
#   05 platform settings             11 developer tooling (vsconfig)
#   06 build flags
# =============================================================================


# =============================================================================
# 01. Defaults & housekeeping
# =============================================================================
# CC is overridable for cross-compilation.
CC ?= gcc
PYTHON ?= python3

# Build options. ?= keeps the command line and the environment in control.
SDL ?= auto
FB ?= 0
NO_AUDIO ?= 0
DEBUG ?= 0
WERROR ?= 1

SOURCE_DIR = source

# Objects go to BUILD_DIR, mirroring source/, so the tree stays free of .o
# files and several variants can build side by side. config/ passes
# BUILD_DIR=build/<plat>/<variant>. Both variables resolve lazily because
# OUTPUT is defined in section 05.
BUILD_DIR ?= build
OUT ?= $(OUTPUT)

# all is the default goal even though assets and vsconfig appear earlier.
.DEFAULT_GOAL := all
.PHONY: all run clean assets vsconfig
.DELETE_ON_ERROR:


# =============================================================================
# 02. SDL detection
# =============================================================================
# macOS ships GNU Make 3.81, from 2006. Two workarounds below keep this file
# parseable there:
#
#   The header probes print '\43include', octal for '#'. A literal '#' inside
#   $(shell ...) starts a Make comment on 3.81 and swallows the closing ')' of
#   the call. Escaped, the same line works on 3.81 and 4.x.
#
#   The basename of $(SHELL) is derived with subst/lastword instead of
#   $(notdir), which arrived in 3.82.
#
# A package counts as installed when pkg-config can describe it or, where
# pkg-config is absent (a bare MinGW toolchain, for instance), when the
# compiler finds its main header on its own search path.
SDL3_FOUND := $(shell pkg-config sdl3 >/dev/null 2>&1 && echo yes)
ifeq ($(SDL3_FOUND),)
    SDL3_FOUND := $(shell printf '\43include <SDL3/SDL.h>\n' | $(CC) -E -x c - >/dev/null 2>&1 && echo yes)
endif
SDL2_FOUND := $(shell pkg-config sdl2 >/dev/null 2>&1 && echo yes)
ifeq ($(SDL2_FOUND),)
    SDL2_FOUND := $(shell printf '\43include <SDL2/SDL.h>\n' | $(CC) -E -x c - >/dev/null 2>&1 && echo yes)
endif
SDL1_FOUND := $(shell sdl-config --version >/dev/null 2>&1 && echo yes)
ifeq ($(SDL1_FOUND),)
    SDL1_FOUND := $(shell printf '\43include <SDL/SDL.h>\n' | $(CC) -E -x c - >/dev/null 2>&1 && echo yes)
endif


# =============================================================================
# 03. SDL flags per version
# =============================================================================
# Compiler and linker flags per version. pkg-config is preferred; the
# fallbacks keep a build working where pkg-config is missing.
SDL3_CFLAGS := $(shell pkg-config --cflags sdl3 2>/dev/null)
SDL3_LIBS   := $(shell pkg-config --libs   sdl3 2>/dev/null || echo "-lSDL3")
# The Windows build links with -static, so ld prefers SDL3's archive
# (libSDL3.a) over the import library. That archive refers to the libraries
# SDL3 was built against, libiconv above all, and only the static closure lists
# them. A plain pkg-config libs line leaves libiconv_open undefined.
# -mwindows is stripped because source/game.c defines plain main(), not
# WinMain (it does not include SDL3/SDL_main.h), and MinGW/lld then looks for
# WinMain and fails to link.
SDL3_LIBS_STATIC := $(filter-out -mwindows,$(shell pkg-config --libs --static sdl3 2>/dev/null || echo "-lSDL3 -liconv"))
SDL2_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL2_LIBS   := $(shell pkg-config --libs   sdl2 2>/dev/null || echo "-lSDL2")
SDL1_CFLAGS := $(shell sdl-config --cflags 2>/dev/null)
SDL1_LIBS   := $(shell sdl-config --libs   2>/dev/null || echo "-lSDL")


# =============================================================================
# 04. Version selection
# =============================================================================
# SDL=1|2|3 pins one version and never substitutes another. Anything else
# (unset, SDL=auto, an unknown value) tries 3, then 2, then 1.
#
# The errors below only fire for build goals. make win, make bare and the other
# config/ orchestrators parse this file on machines that may have no SDL yet,
# because they provision it in ./local before driving the real builds. No
# explicit goal counts as the default goal, all.
SOME_BUILD_GOAL := $(if $(strip $(MAKECMDGOALS)),$(filter all vsconfig,$(MAKECMDGOALS)),all)

SDL_PIN := $(filter 1 2 3,$(strip $(SDL)))

ifeq ($(SDL_PIN),)
    ifeq ($(SDL3_FOUND),yes)
        SDL_VER := 3
    else
        ifeq ($(SDL2_FOUND),yes)
            SDL_VER := 2
        else
            ifeq ($(SDL1_FOUND),yes)
                SDL_VER := 1
            else
                SDL_VER :=
            endif
        endif
    endif
else
    SDL_VER := $(SDL_PIN)
endif

# A pinned version that is not installed is an error. Build goals only.
ifneq ($(SDL_VER),)
ifneq ($(SOME_BUILD_GOAL),)
    ifeq ($(SDL_VER),3)
        ifneq ($(SDL3_FOUND),yes)
            $(error SDL=3 was requested but SDL3 was not found (install libsdl3-dev or mingw-w64-*-sdl3))
        endif
    endif
    ifeq ($(SDL_VER),2)
        ifneq ($(SDL2_FOUND),yes)
            $(error SDL=2 was requested but SDL2 was not found (install libsdl2-dev or mingw-w64-*-SDL2))
        endif
    endif
    ifeq ($(SDL_VER),1)
        ifneq ($(SDL1_FOUND),yes)
            $(error SDL=1 was requested but SDL 1.2 was not found (install libsdl1.2-dev or mingw-w64-*-SDL))
        endif
    endif
endif
endif

# No SDL at all: explain and stop. Build goals only.
ifeq ($(SDL_VER),)
ifneq ($(SOME_BUILD_GOAL),)
    $(info )
    $(info Minicraft builds against SDL 1.2, SDL2 or SDL3, and none of them is installed.)
    $(info )
    $(info   SDL3 found : $(if $(SDL3_FOUND),yes,no))
    $(info   SDL2 found : $(if $(SDL2_FOUND),yes,no))
    $(info   SDL1 found : $(if $(SDL1_FOUND),yes,no))
    $(info )
    $(info Debian/Ubuntu : sudo apt-get install libsdl3-dev)
    $(info MSYS2/MinGW   : pacman -S $$MINGW_PACKAGE_PREFIX-sdl3)
    $(info )
    $(error no usable SDL found - install SDL3 (preferred), SDL2 or SDL 1.2 and try again)
endif
endif


# =============================================================================
# 05. Platform settings
# =============================================================================
# $(OS) is make's built-in: "Windows_NT" on Windows, the uname string
# everywhere else. The target triple is checked as well, so a Linux or macOS
# cross-compile to MinGW or LLVM-MinGW picks the Windows block.
TARGET_MACHINE := $(shell $(CC) -dumpmachine 2>/dev/null)
IS_WINDOWS := $(if $(filter Windows_NT,$(OS)),1,$(if $(findstring mingw,$(TARGET_MACHINE)),1,))
CC_IS_CLANG := $(findstring clang,$(shell $(CC) --version 2>/dev/null))

ifeq ($(IS_WINDOWS),1)
    # ===================== Windows (MinGW / LLVM-MinGW) =====================
    OUTPUT = game.exe

    # Self-contained executable: the C runtime and SDL link in statically.
    # In LINK_FLAGS, not CFLAGS, so Clang with -Werror does not fail with
    # -Wunused-command-line-argument while compiling. Clang links compiler-rt
    # statically by default and warns on -static-libgcc, hence the guard.
    LINK_FLAGS += -static
    ifeq ($(CC_IS_CLANG),)
        LINK_FLAGS += -static-libgcc
    endif

    # Windows system libraries every SDL backend needs.
    WIN_SYS_LIBS := \
        -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 \
        -lole32 -loleaut32 -lversion -luuid -ladvapi32 \
        -lsetupapi -lshell32

    ifeq ($(SDL_VER),1)
        # SDL 1.2 on Windows (MSYS2 MINGW32, package mingw-w64-i686-SDL).
        #
        # The static libSDL.a was built with DirectX 5/6/7 support and
        # references COM GUIDs defined in dxguid (IID_*, GUID_*) and ddraw (some
        # DirectDraw symbols), so -ldxguid -lddraw must follow -lSDL.
        CFLAGS += -DUSE_SDL1 $(SDL1_CFLAGS)
        LDFLAGS += \
            -lmingw32 -lSDLmain -lSDL -ldxguid -lddraw -ldinput8 -lm \
            $(WIN_SYS_LIBS)
    else ifeq ($(SDL_VER),2)
        # SDL2
        CFLAGS += -DUSE_SDL2 $(SDL2_CFLAGS)
        LDFLAGS += \
            -lmingw32 -lSDL2main -lSDL2 -lm -ldinput8 \
            $(WIN_SYS_LIBS)
    else
        # SDL3 has no SDL3main: SDL 3 dropped SDLmain, so plain main() links.
        #
        # SDL3_LIBS_STATIC rather than the plain variable, because -static makes
        # this a static link and SDL3's own dependencies have to be named after
        # -lSDL3. See section 03.
        CFLAGS += -DUSE_SDL3 $(SDL3_CFLAGS)
        LDFLAGS += \
            -lmingw32 \
            $(SDL3_LIBS_STATIC) \
            -lm -ldinput8 \
            $(WIN_SYS_LIBS)
    endif

else
    # ===================== Unix (Linux, macOS, BSDs) =====================
    OUTPUT = game

    ifeq ($(SDL_VER),1)
        # SDL 1.2
        CFLAGS += -DUSE_SDL1 $(SDL1_CFLAGS)
        LDFLAGS += $(SDL1_LIBS) -lm
    else ifeq ($(SDL_VER),2)
        # SDL2
        CFLAGS += -DUSE_SDL2 $(SDL2_CFLAGS)
        LDFLAGS += $(SDL2_LIBS) -lm
    else
        # SDL3
        CFLAGS += -DUSE_SDL3 $(SDL3_CFLAGS)
        LDFLAGS += $(SDL3_LIBS) -lm
    endif

    # The crash report calls backtrace(), which the BSDs ship in a library of
    # its own. glibc and macOS have it in libc.
    ifneq ($(findstring bsd,$(TARGET_MACHINE)),)
        LDFLAGS += -lexecinfo
    endif

    # SDL_VER is 1, 2 or 3 after section 04, so this only fires if the block
    # above is edited wrongly. The sources need one -DUSE_SDL define.
    ifeq ($(filter -DUSE_SDL%,$(CFLAGS)),)
        CFLAGS += -DUSE_SDL3
    endif

    # Framebuffer hint, Linux only. It gates the KMSDRM and fbcon preference
    # in source/sdl_compat.h.
    ifeq ($(FB),1)
        CFLAGS += -DUSE_FB
    endif
endif

# Embedded targets without sound.
ifeq ($(NO_AUDIO),1)
    CFLAGS += -DNO_AUDIO
endif


# =============================================================================
# 06. Build flags
# =============================================================================
# Optimization and base warnings, shared by every platform. DEBUG=1 is the
# build vsconfig uses for F5 debugging.
ifeq ($(DEBUG),1)
    CFLAGS += \
        -Wall \
        -Wextra \
        -g \
        -O0
else
    CFLAGS += \
        -Wall \
        -Wextra \
        -O2
endif

# ---- Warnings ------------------------------------------------------------
# -Wall -Wextra plus checks that cost nothing at run time and catch real bugs:
# undefined macros, VLAs, obvious NULL dereferences, jumps over an
# initialisation, dubious formats.
#
# Three suppressions, each for one compiler quirk.
#
#   -Wno-alloc-size-larger-than
#     GCC 15 turns -Walloc-size-larger-than on by itself and cannot prove that
#     a validated int * int is positive before the cast to size_t, so the
#     product looks like an astronomical allocation. Every dimension product in
#     the tree has that shape: level_create, screen_create, prevBuf and the
#     three levelgen maps.
#
#   -Wno-unused-but-set-global
#     Clang 22 enables it under -Wall and flags a counter that is only written
#     once the LOG_* calls that read it compile away (the tick and frame counters
#     in source/initializer.c are the usual candidates on release builds).
#
#   -Wno-cast-function-type-strict
#     Clang's exact-type variant. The port installs virtual methods by casting
#     a subclass function to the base signature (source/entity/*.c,
#     source/level/level.c). That is sound because every class keeps its base
#     struct first, but the function types are not C compatible: void
#     (*)(Player*) is not void (*)(Entity*). Clang 19 split this check out of
#     -Wcast-function-type and every one of those assignments became a -Werror
#     failure on macOS, FreeBSD, OpenBSD and CLANGARM64.
#
# -Wcast-function-type itself stays. It checks arity, widths and return type,
# and a cast that changed the argument list would corrupt the stack. GCC has
# only that ABI check and ignores the -Wno- quietly; the probe below drops it
# on clangs older than 16.
WARNINGS ?= \
    -Wall -Wextra \
    -Wundef \
    -Wvla \
    -Wnull-dereference \
    -Wjump-misses-init \
    -Wunused-macros \
    -Wformat=2 \
    -Wcast-function-type \
    -Wno-cast-function-type-strict \
    -Wno-alloc-size-larger-than \
    -Wno-unused-but-set-global

# GCC and clang disagree about which of these exist: clang 19 does not know
# -Wjump-misses-init and rejects even the -Wno- form of
# -Walloc-size-larger-than. With -Werror an unknown flag is a build failure,
# so each one is probed against the compiler in use. Any diagnostic at all on
# an empty file drops the flag, including the "unknown warning option" warning
# that -Werror would promote to an error.
WARNINGS_PROBE = $(shell $(CC) $1 -fsyntax-only -x c /dev/null 2>&1)
CFLAGS += $(strip $(foreach f,$(WARNINGS),$(if $(call WARNINGS_PROBE,$(f)),,$(f))))

# -Werror by default. make WERROR=0 turns it off for old toolchains.
ifeq ($(WERROR),1)
    CFLAGS += -Werror
endif

# ---- Logging (source/debug_handler.h) -------------------------------------
# LOG=0 silent, 1 errors, 2 warnings, 3 info, 4 trace. Release starts at 2,
# DEBUG=1 at 4.
ifeq ($(DEBUG),1)
    LOG ?= 4
    CFLAGS += -DDEBUG_BUILD
else
    LOG ?= 2
endif
CFLAGS += -DLOG_LEVEL=$(LOG)


# =============================================================================
# 07. Sources & objects
# =============================================================================
# Every .c and .h under source/, three directories deep, is part of the build,
# so a new directory needs no Makefile change. The ISO initramfs init has its
# own main() and lives in config/bare/iso/, built by config/bare/Makefile.
SOURCES = $(wildcard \
    $(SOURCE_DIR)/*.c \
    $(SOURCE_DIR)/*/*.c \
    $(SOURCE_DIR)/*/*/*.c \
)
HEADERS = $(wildcard \
    $(SOURCE_DIR)/*.h \
    $(SOURCE_DIR)/*/*.h \
    $(SOURCE_DIR)/*/*/*.h \
)

# .c files become .o files under BUILD_DIR, mirroring source/. With BUILD_DIR
# empty the old in-tree layout is kept and VPATH is not needed.
ifeq ($(BUILD_DIR),)
    OBJECTS = $(SOURCES:.c=.o)
else
    OBJECTS = $(patsubst $(SOURCE_DIR)/%.c,$(BUILD_DIR)/%.o,$(SOURCES))
endif


# =============================================================================
# 08. Asset packing (python3, stdlib only)
# =============================================================================
# The generated files are committed, so these rules run only when an asset is
# newer than its C source. On hosts without python3 the committed files are
# used as they are; the order-only prerequisite below arranges that.
GENERATED_DIR = $(SOURCE_DIR)/extern
GEN_ICONS     = $(GENERATED_DIR)/icons_data.c $(GENERATED_DIR)/icons_data.h
GEN_SOUNDS    = $(GENERATED_DIR)/sound_data.c
GEN_MATH      = $(GENERATED_DIR)/math_data.h
GEN_FILES     = $(GEN_ICONS) $(GEN_SOUNDS) $(GEN_MATH)

# Both generators use only the standard library.
HAVE_PYTHON := $(shell $(PYTHON) --version >/dev/null 2>&1 && echo 1)

ifeq ($(HAVE_PYTHON),1)
# Spritesheet: assets/icons.png -> source/extern/icons_data.c/.h
$(GEN_ICONS): assets/icons.png scripts/spritesheet2c.py
	@mkdir -p $(GENERATED_DIR)
	@$(PYTHON) scripts/spritesheet2c.py assets/icons.png $(GENERATED_DIR)/icons_data icons

# Sounds: assets/*.wav -> source/extern/sound_data.c
$(GEN_SOUNDS): $(wildcard assets/*.wav) scripts/sound2c.py $(SOURCE_DIR)/sound/sound.h
	@mkdir -p $(GENERATED_DIR)
	@$(PYTHON) scripts/sound2c.py $(GENERATED_DIR)/sound_data.c $(wildcard assets/*.wav)

# Sine table: scripts/mathtable2c.py -> source/extern/math_data.h
# Computed from pi, so it is rebuilt only when the generator or
# FASTMATH_TABLE_SIZE in utils/fastmath.h changes. The script takes the size as
# --size and the generated header asserts against it.
$(GEN_MATH): scripts/mathtable2c.py $(SOURCE_DIR)/utils/fastmath.h
	@mkdir -p $(GENERATED_DIR)
	@$(PYTHON) scripts/mathtable2c.py $(GENERATED_DIR)/math_data.h
endif

# The extern sources must exist before anything compiles. Order-only, so only
# presence counts and timestamps are ignored.
$(OBJECTS): | $(GEN_FILES)


# =============================================================================
# 09. Build rules
# =============================================================================
# Compile each .c file into a .o file.
#
# Out-of-tree builds use a static pattern rule. A plain "%.o: %.c" cannot match
# a target such as build/<plat>/<v>/game.c, because a prerequisite containing a
# slash is looked up under every VPATH directory instead of by basename. The
# static form names the source path, so VPATH plays no part. Without it make
# would report success with zero objects, since the order-only rule above gives
# every target a rule and the missing files are skipped at link time.
ifneq ($(BUILD_DIR),)
$(BUILD_DIR)/%.o: $(SOURCE_DIR)/%.c $(HEADERS)
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
else
%.o: %.c $(HEADERS)
	@$(CC) $(CFLAGS) -c $< -o $@
endif

# Link the objects into the executable.
$(OUT): $(OBJECTS)
	@mkdir -p $(dir $@)
	@$(CC) $(LINK_FLAGS) $(OBJECTS) $(LDFLAGS) -o $@


# =============================================================================
# 10. Targets
# =============================================================================
# Default target.
all: $(OUT)

# Run the game. The top-level Makefile has its own run target, which provisions
# dependencies and runs the dist/ binary, so this one only applies when the file
# is used directly: make -f scripts/minicraft.mk run.
ifndef MINICRAFT_RUN_OVERRIDE
ifeq ($(SDL_VER),)
run:
	@echo "no usable SDL found -- install SDL3 (preferred), SDL2 or SDL 1.2 and retry" >&2
	@exit 1
else
run: $(OUT)
	@$(OUT)
endif
endif

# Remove build artifacts.
clean:
	@if [ -n "$(BUILD_DIR)" ]; then rm -rfv $(BUILD_DIR); fi
	@rm -fv $(OUT)
	@find $(SOURCE_DIR) -name '*.o' -type f -delete

# Re-pack every asset.
assets:
ifeq ($(HAVE_PYTHON),1)
	@mkdir -p $(GENERATED_DIR)
	@$(PYTHON) scripts/spritesheet2c.py assets/icons.png $(GENERATED_DIR)/icons_data icons
	@$(PYTHON) scripts/sound2c.py $(GENERATED_DIR)/sound_data.c assets/*.wav
	@$(PYTHON) scripts/mathtable2c.py $(GENERATED_DIR)/math_data.h
else
	@echo "ERROR: $(PYTHON) not found - cannot regenerate assets." >&2; \
	echo "       The committed files in $(GENERATED_DIR)/ will be used by the normal build." >&2; \
	exit 1
endif


# =============================================================================
# 11. Developer tooling: VSCode config generation (make vsconfig)
# =============================================================================
# Writes .vscode/c_cpp_properties.json, tasks.json, launch.json and
# settings.json for this machine: the compiler from CC (absolute path and
# target triple), its system include directories, and the active defines
# (SDL=, FB=, NO_AUDIO=, DEBUG=).
# Works on Linux, macOS and Windows (MinGW/MSYS2) and needs GNU Make 4.0.
#
#   make vsconfig                            default build
#   make vsconfig SDL=1                      SDL 1.2 build
#   CC=riscv64-linux-gnu-gcc make vsconfig   cross toolchain

VSCODE_DIR = .vscode

# make's own path, with backslashes converted for a JSON string. The
# substitution uses a single backslash: a doubled one would delete the
# separators instead of converting them.
VSC_MAKE := $(subst \,/,$(MAKE))

comma := ,
vsc_empty :=
vsc_sp := $(vsc_empty) $(vsc_empty)
# vsc_list, a b c  ->  "a", "b", "c"     (strict JSON list content)
vsc_list = $(subst @,,$(subst @$(vsc_sp),$(comma)$(vsc_sp),$(strip $(foreach i,$(strip $1),"$(subst \,/,$i)"@))))

# --- compiler detection -----------------------------------------------------
# Everything below that shells out is guarded by MAKECMDGOALS: these
# assignments run at parse time, so an unguarded $(shell) would also run for
# make clean.
#
# The redirects depend on which shell make uses. sh syntax would create a file
# named nul under cmd.exe and cmd syntax would create one under sh, so pick per
# shell. make uses sh.exe when it is in PATH and cmd.exe otherwise.
#
# $(notdir) needs make 3.82 and this runs at parse time, so the basename of
# $(SHELL) comes from subst/lastword.
VSC_SHELL_NAME := $(lastword $(subst /, ,$(subst \,/,$(SHELL))))
ifneq ($(filter sh sh.exe bash bash.exe dash,$(VSC_SHELL_NAME)),)
    VSC_POSIX_SHELL := 1
else
    VSC_POSIX_SHELL :=
endif

ifeq ($(filter vsconfig,$(MAKECMDGOALS)),vsconfig)
    ifeq ($(VSC_POSIX_SHELL),1)
        VSC_CC  := $(shell command -v $(firstword $(CC)) 2>/dev/null)
        VSC_GDB := $(shell command -v gdb 2>/dev/null)
        VSC_MKDIR_ERR := $(shell mkdir -p $(VSCODE_DIR) 2>&1)
    else
        VSC_CC  := $(subst \,/,$(firstword $(shell where $(firstword $(CC)) 2>nul)))
        VSC_GDB := $(subst \,/,$(firstword $(shell where gdb 2>nul)))
        VSC_MKDIR_ERR := $(shell if not exist "$(VSCODE_DIR)" mkdir "$(VSCODE_DIR)" 2>&1)
    endif
    # Target triple, e.g. x86_64-linux-gnu or i686-w64-mingw32.
    VSC_TRIPLE := $(shell $(CC) -dumpmachine)
    # System include dirs as reported by the compiler. Input comes from stdin,
    # so no null device is needed: nul and /dev/null are shell-dependent.
    VSC_SYSINC := $(shell echo | $(CC) -E -Wp,-v -xc - 2>&1 | sed -n 's/^ \{1,\}\(.*\)/\1/p')
endif
ifeq ($(VSC_CC),)
    VSC_CC := $(firstword $(CC))
endif
ifeq ($(VSC_GDB),)
    VSC_GDB := gdb
endif
ifeq ($(OS),Windows_NT)
    VSC_OSNAME := Windows
else
    VSC_OSNAME := Linux
endif
VSC_ARCH := $(firstword $(subst -, ,$(VSC_TRIPLE)))

# --- intelliSenseMode from OS + arch ----------------------------------------
ifeq ($(OS),Windows_NT)
    VSC_IDE_OS := windows
else
    VSC_IDE_OS := linux
endif
ifneq ($(filter i%86 i386,$(VSC_ARCH)),)
    VSC_MODE := $(VSC_IDE_OS)-gcc-x86
else ifneq ($(filter arm armv% armhf,$(VSC_ARCH)),)
    VSC_MODE := $(VSC_IDE_OS)-gcc-arm
else ifneq ($(filter aarch64 arm64,$(VSC_ARCH)),)
    VSC_MODE := $(VSC_IDE_OS)-gcc-arm64
else
    # x86_64, riscv64, mips64 and friends: best-effort 64-bit mode.
    VSC_MODE := $(VSC_IDE_OS)-gcc-x64
endif

# --- include dirs and defines of the active configuration --------------------
# Extra -I flags, e.g. from sdl-config --cflags with SDL=1.
VSC_SDLINC := $(patsubst -I%,%,$(filter -I%,$(CFLAGS)))
VSC_DEFINES := $(patsubst -D%,%,$(filter -D%,$(CFLAGS)))

VSC_ALLINC := $${workspaceFolder}/source $(VSC_SDLINC) $(VSC_SYSINC)

VSC_CONFNAME := Minicraft-$(VSC_OSNAME)-SDL$(SDL)$(if $(filter 1,$(FB)),-FB)$(if $(filter 1,$(NO_AUDIO)),-NOAUDIO)$(if $(filter 1,$(DEBUG)),-DEBUG)

# VSCODE_DIR is created at parse time by the block above. Make expands a whole
# recipe before running its first line, so the $(file ...) calls below could
# never rely on a mkdir in the same recipe.

# --- JSON payloads ------------------------------------------------------------
define VSCODE_CPROPS
{
    "version": 4,
    "configurations": [
        {
            "name": "$(VSC_CONFNAME)",
            "compilerPath": "$(VSC_CC)",
            "compilerArgs": [],
            "intelliSenseMode": "$(VSC_MODE)",
            "cStandard": "gnu11",
            "includePath": [ $(call vsc_list,$(VSC_ALLINC)) ],
            "defines": [ $(call vsc_list,$(VSC_DEFINES)) ],
            "browse": {
                "path": [ "$${workspaceFolder}/source" ],
                "limitSymbolsToIncludedHeaders": true
            }
        }
    ]
}
endef

define VSCODE_TASKS
{
    "version": "2.0.0",
    "tasks": [
        {
            "label": "build",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [],
            "group": { "kind": "build", "isDefault": true },
            "problemMatcher": [ "$$gcc" ],
            "detail": "Default build (SDL$(SDL_VER))"
        },
        {
            "label": "build-debug",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "DEBUG=1" ],
            "group": "build",
            "problemMatcher": [ "$$gcc" ],
            "detail": "Debug build (-g -O0) - used by F5"
        },
        {
            "label": "build-sdl3",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "SDL=3" ],
            "group": "build",
            "detail": "SDL 3 build (pinned)"
        },
        {
            "label": "build-sdl2",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "SDL=2" ],
            "group": "build",
            "detail": "SDL 2 build (pinned)"
        },
        {
            "label": "build-sdl1",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "SDL=1" ],
            "group": "build",
            "problemMatcher": [ "$$gcc" ],
            "detail": "SDL 1.2 build"
        },
        {
            "label": "build-fb",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "FB=1" ],
            "group": "build",
            "problemMatcher": [ "$$gcc" ],
            "detail": "Framebuffer build (KMSDRM/fbcon, Linux)"
        },
        {
            "label": "build-no-audio",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "NO_AUDIO=1" ],
            "group": "build",
            "problemMatcher": [ "$$gcc" ],
            "detail": "Silent build (embedded, no audio)"
        },
        {
            "label": "run",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "run" ],
            "dependsOn": [ "build" ],
            "problemMatcher": [],
            "detail": "Build and run the game"
        },
        {
            "label": "clean",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "clean" ],
            "problemMatcher": [],
            "detail": "Remove objects and binary"
        },
        {
            "label": "assets",
            "type": "shell",
            "command": "$(VSC_MAKE)",
            "args": [ "assets" ],
            "problemMatcher": [],
            "detail": "Re-pack PNG/WAV assets into C arrays (needs python3)"
        }
    ]
}
endef

define VSCODE_LAUNCH
{
    "version": "0.2.0",
    "configurations": [
        {
            "name": "Debug Minicraft (gdb)",
            "type": "cppdbg",
            "request": "launch",
            "program": "$${workspaceFolder}/$(OUTPUT)",
            "args": [],
            "stopAtEntry": false,
            "cwd": "$${workspaceFolder}",
            "environment": [],
            "externalConsole": false,
            "MIMode": "gdb",
            "miDebuggerPath": "$(VSC_GDB)",
            "setupCommands": [
                {
                    "description": "Enable pretty-printing for gdb",
                    "text": "-enable-pretty-printing",
                    "ignoreFailures": true
                }
            ],
            "preLaunchTask": "build-debug"
        }
    ]
}
endef

define VSCODE_SETTINGS
{
    /*
     * Workspace settings written by `make vsconfig`.
     * Regenerated on every run: edit the Makefile, not this file.
     */
    "C_Cpp.default.compilerPath": "$(VSC_CC)",
    "C_Cpp.default.cStandard": "gnu11",
    "C_Cpp.default.intelliSenseMode": "$(VSC_MODE)",

    /*
     * Squiggles stay on. The false positive this workspace used to show,
     * "duplicate association type" on the game_set_menu() overload, comes from
     * the extension treating the menu_id enum and int as the same type.
     *
     * game.h hides the redundant int association behind #ifdef __INTELLISENSE__,
     * so the extension sees no duplicate and real compilers keep the branch.
     * Disabling errorSquiggles would drop every genuine diagnostic as well.
     */
    "C_Cpp.errorSquiggles": "enabledIfIncludesResolve",
    "C_Cpp.intelliSenseEngine": "default",

    /* Headers here are C, not C++. */
    "files.associations": {
        "*.h": "c"
    },
    "C_Cpp.autoAddFileAssociations": false
}
endef

vsconfig:
ifneq ($(firstword $(sort 4.0 $(MAKE_VERSION))),4.0)
	@echo "ERROR: 'make vsconfig' requires GNU Make >= 4.0 (found $(MAKE_VERSION))." && exit 1
else
ifneq ($(VSC_MKDIR_ERR),)
	@echo "vsconfig: ERROR: cannot create $(VSCODE_DIR)/: $(VSC_MKDIR_ERR)" && exit 1
endif
	@$(file > $(VSCODE_DIR)/c_cpp_properties.json,$(VSCODE_CPROPS))$(file > $(VSCODE_DIR)/tasks.json,$(VSCODE_TASKS))$(file > $(VSCODE_DIR)/launch.json,$(VSCODE_LAUNCH))$(file > $(VSCODE_DIR)/settings.json,$(VSCODE_SETTINGS))echo "vsconfig: generated $(VSCODE_DIR)/c_cpp_properties.json, tasks.json, launch.json, settings.json"
	@echo "vsconfig: compiler         = $(VSC_CC)  [$(VSC_TRIPLE)]"
	@echo "vsconfig: intelliSenseMode = $(VSC_MODE)"
	@echo "vsconfig: defines          = $(VSC_DEFINES)"
	@echo "vsconfig: gdb              = $(VSC_GDB)"
endif
