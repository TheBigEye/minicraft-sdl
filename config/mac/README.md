# macOS build config

Builds the macOS SDL3 target of the release matrix:

| variant     | target        | SDL  | compiler |
|-------------|---------------|------|----------|
| `mac-arm64` | Apple Silicon | SDL3 | `cc` (Apple clang) |

## Usage

```sh
make mac                      # build target + zip (on a Mac)
python3 config/mac/build.py   # same, directly
python3 config/mac/build.py --run
```

SDL3 is taken from Homebrew (`brew install sdl3`) when the compiler can see
it; otherwise it is downloaded and built from source into `local/` (CMake
included, pinned). `local/` is deleted after the build (`--keep-local` keeps
it).

Output:

```
dist/mac/mac-arm64/minicraft
dist/minicraft_<v>_mac-arm64.zip
```
