# Minicraft on SerenityOS (x86-64)

Use a SerenityOS image from the **same commit** recorded in `SERENITY-REVISION.txt` and install the SDL2 port (including its dependencies) into that image. This is not a standalone binary for arbitrary SerenityOS snapshots.

On Linux x86-64, `make serenity` builds the pinned SDK, sysroot and SDL2 port in Docker if the image is not already present. It then builds and packages Minicraft. The cold SDK build takes substantially longer than the game build.

With an already-built GNU SerenityOS checkout that includes SDL2 Ports, use `SERENITY_SOURCE_DIR=/path/to/serenity make serenity` instead.
