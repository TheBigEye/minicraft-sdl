# Windows build config

Builds every Windows variant of the release matrix (self-contained `.exe`
files: C runtime and SDL linked in statically):

| variant     | target     | SDL     | compiler source                                  |
|-------------|------------|---------|--------------------------------------------------|
| `ucrt64-sdl2` | x64 UCRT | SDL2    | MSYS2 UCRT64 `gcc` or `x86_64-w64-mingw32ucrt-gcc` |
| `ucrt64-sdl1` | x64 UCRT | SDL 1.2 | same                                             |
| `ucrt64-sdl3` | x64 UCRT | SDL3    | same                                             |
| `mingw32-sdl2` | i686 MinGW | SDL2  | MSYS2 MINGW32 `gcc` or `i686-w64-mingw32-gcc`    |
| `mingw32-sdl1` | i686 MinGW | SDL 1.2 | same                                             |
| `mingw32-sdl3` | i686 MinGW | SDL3   | same                                             |

## Usage

```
make win                       # everything (top level, from any host)
python config/win/build.py     # same, from here
python config/win/build.py --variants=ucrt64-sdl2
python config/win/build.py --run     # inside an MSYS2 shell: build + play
```

On MSYS2 the current shell picks the native toolchain (UCRT64 shell builds
the `ucrt64-*` variants, a MINGW32 shell the `mingw32-*` ones). On Linux the
mingw-w64 cross compilers are used when installed; otherwise those variants
are skipped with the exact package to install. SDL missing for a toolchain
is downloaded to `local/` and built from source (same version pins as the
CI), then `local/` is deleted afterwards.

Output:

```
dist/win/<variant>/minicraft.exe
dist/minicraft_<v>_exe.zip
```
