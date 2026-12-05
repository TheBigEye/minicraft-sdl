# Windows build config

Builds the Windows SDL3 targets of the release matrix:

| variant     | arch   | runtime    | SDL  | compiler (MSYS2 / cross) |
|-------------|--------|------------|------|--------------------------|
| `win-x64`   | x86_64 | UCRT       | SDL3 | `gcc` (UCRT64) / `x86_64-w64-mingw32ucrt-gcc` |
| `win-x86`   | i686   | MinGW32    | SDL3 | `gcc` (MINGW32) / `i686-w64-mingw32-gcc` |
| `win-arm64` | ARM64  | CLANGARM64 | SDL3 | `clang` (CLANGARM64) / `aarch64-w64-mingw32-clang` (llvm-mingw) |

## Usage

```sh
make win                               # build every buildable target + zips
python3 config/win/build.py            # same, directly
python3 config/win/build.py --variants=win-x64
python3 config/win/build.py --variants=win-arm64
python3 config/win/build.py --run      # build & run (inside an MSYS2 shell)
```

Whatever SDL3 the toolchain cannot see is downloaded and built from source
into `local/` (same pinned version as CI, including CMake when missing), and
deleted afterwards (`--keep-local` preserves it for fast rebuilds).

Output:

```
dist/win/win-x64/minicraft.exe
dist/win/win-x86/minicraft.exe
dist/win/win-arm64/minicraft.exe
dist/minicraft_<v>_win-x64.zip
dist/minicraft_<v>_win-x86.zip
dist/minicraft_<v>_win-arm64.zip
```
