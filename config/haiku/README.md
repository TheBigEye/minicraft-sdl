# Minicraft on Haiku

- **haiku-x64**: Haiku R1/beta6 x86-64. Install the SDL3 runtime with `pkgman install libsdl3`, then run `./minicraft` from Terminal. For a native build, install `make cmd:pkg_config libsdl3_devel cmd:gcc haiku_devel python3` with `pkgman` and run `make haiku`.
- **haiku-x86**: 32-bit hybrid Haiku, **modern GCC 13 secondary x86 ABI**, not BeOS/GCC2. On Linux x86-64 with Docker, `make haiku` uses Haiku's official R1/beta5 cross SDK, links SDL3 statically, and uses Haiku's system libraries. Run `./minicraft` from Terminal on a matching hybrid system.

For an unpacked cross SDK, use `HAIKU_X86_SDK=/path/to/cross-tools-x86 make haiku`.
