# macOS build config

Builds the macOS variant of the release matrix:

| variant  | target          | SDL  | compiler |
|----------|-----------------|------|----------|
| `mac-sdl3` | host arch (Apple Silicon or Intel) | SDL3 | `cc` (Apple clang) |

## Usage

```
make mac                      # everything (on a Mac)
python3 config/mac/build.py   # same, from here
python3 config/mac/build.py --run
```

SDL3 is taken from Homebrew (`brew install sdl3`) when the compiler can see
it; otherwise it is downloaded and built from source into `local/` (CMake
included, pinned). `local/` is deleted after the build (`--keep-local` keeps
it).

Output:

```
dist/mac/mac-sdl3/minicraft
dist/minicraft_<v>_app.zip
```
