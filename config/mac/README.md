# macOS build config

Builds both macOS SDL3 targets of the release matrix (each linked statically
against SDL3 compiled from source, with zero Homebrew dylib dependencies):

| variant     | target             | min macOS | SDL          | compiler |
|-------------|--------------------|-----------|--------------|----------|
| `mac-arm64` | Apple Silicon      | 11.0      | static SDL3  | `cc -arch arm64 -mmacosx-version-min=11.0` |
| `mac-intel` | Intel (`x86_64`)   | 10.14     | static SDL3  | `cc -arch x86_64 -mmacosx-version-min=10.14` |

## Usage

```sh
make mac                                    # build both targets + zips (on a Mac)
python3 config/mac/build.py                 # same, directly
python3 config/mac/build.py --variants=mac-arm64
python3 config/mac/build.py --variants=mac-intel
python3 config/mac/build.py --run
```

SDL3 is downloaded and compiled statically into `local/` for each architecture
(`CMAKE_OSX_ARCHITECTURES`), so both `mac-arm64` and `mac-intel` can be built
on a single Mac (Apple Silicon or Intel). `local/` is deleted afterwards
(`--keep-local` preserves it for fast rebuilds).

Output:

```
dist/mac/mac-arm64/minicraft
dist/mac/mac-intel/minicraft
dist/minicraft_<v>_mac-arm64.zip
dist/minicraft_<v>_mac-intel.zip
```
