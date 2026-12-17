#!/usr/bin/env bash
# Native DOS protected-mode executable, cross-built on Linux x86-64.
#
#   bash config/freedos/build.sh                 # fetch, build, package
#   bash config/freedos/build.sh --download-only  # only fetch the pinned
#                                                 # artifacts (used by CI to
#                                                 # fill the Actions cache
#                                                 # before the long build)
#
# Every artifact this script downloads is pinned by SHA-256 and fetched from a
# list of mirrors. The pin is what makes trying several hosts safe: a mirror
# can be down, slow or serving an error page, but it cannot inject anything,
# because anything that does not hash to the expected value is discarded and
# the next URL is tried.
#
# The mirrors exist because the canonical host for CWSDPMI, www.delorie.com,
# disappeared (DNS for it stopped resolving), and that alone turned a green
# FreeDOS job red. The order below is what the search found alive and
# byte-identical; the Actions cache in front of all of it means a repeat run
# does not need any of them reachable at all.
set -euo pipefail
cd "$(dirname "$0")/../.."

work="$PWD/build/freedos-x86"
out="$PWD/dist/freedos/freedos-x86"
download_only=0

for arg in "$@"; do
    case "$arg" in
        --download-only) download_only=1 ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

mkdir -p "$work" "$out"

# Where downloads are kept between runs. CI restores .dl-cache/freedos from the
# Actions cache before this script runs and saves it afterwards, so a build on
# a day when every mirror is unreachable still works; locally the same
# directory just saves bandwidth.
dl_cache="${MINICRAFT_DL_CACHE:-$work/downloads}"
mkdir -p "$dl_cache"

# fetch_file SHA256 DEST URL [URL...]
#
# Looks for the artifact in three places, in order: the destination (a previous
# run), the download cache, and then the mirrors. Downloads go to a .tmp file
# and are only moved into place once the hash matches, so an interrupted fetch
# can never leave a half-file that looks valid.
fetch_file() {
    local sha=$1 dest=$2
    shift 2
    local urls=("$@")
    local cached="$dl_cache/$(basename "$dest")"
    local url

    if [[ -f "$dest" ]] && echo "$sha  $dest" | sha256sum -c --status 2>/dev/null; then
        echo "  $(basename "$dest"): already present"
        cp -f "$dest" "$cached" 2>/dev/null || true
        return 0
    fi

    if [[ -f "$cached" ]]; then
        if echo "$sha  $cached" | sha256sum -c --status 2>/dev/null; then
            cp -f "$cached" "$dest"
            echo "  $(basename "$dest"): from download cache"
            return 0
        fi
        echo "  $(basename "$dest"): cached copy is corrupt, dropping it" >&2
        rm -f "$cached"
    fi

    for url in "${urls[@]}"; do
        [[ -n "$url" ]] || continue
        echo "  $(basename "$dest"): GET $url"
        if curl --fail --location --silent --show-error \
                --retry 3 --retry-delay 3 --retry-connrefused \
                --connect-timeout 20 --max-time "${MINICRAFT_DL_MAX_TIME:-1800}" \
                --output "$dest.tmp" "$url"; then
            if echo "$sha  $dest.tmp" | sha256sum -c --status 2>/dev/null; then
                mv -f "$dest.tmp" "$dest"
                cp -f "$dest" "$cached" 2>/dev/null || true
                echo "  $(basename "$dest"): ok ($(wc -c < "$dest") bytes)"
                return 0
            fi
            echo "  $(basename "$dest"): $url served the wrong bytes (sha256 mismatch), next mirror" >&2
            rm -f "$dest.tmp"
        else
            echo "  $(basename "$dest"): $url unreachable, next mirror" >&2
            rm -f "$dest.tmp"
        fi
    done

    {
        echo "::error::Could not obtain $(basename "$dest") from any source."
        echo "  expected sha256: $sha"
        echo "  tried:"
        printf '    %s\n' "${urls[@]}"
        echo "  If every host is down, seed the cache instead: download the file"
        echo "  anywhere, verify it hashes to the value above, and drop it in"
        echo "  $dl_cache (CI: restore/save .dl-cache/freedos via actions/cache)."
    } >&2
    return 1
}

# fetch_tar SHA256 ARCHIVE URL... -- DESTDIR
fetch_tar() {
    local sha=$1 file=$2
    shift 2
    local urls=()
    while [[ $# -gt 0 && "$1" != "--" ]]; do
        urls+=("$1")
        shift
    done
    shift || true
    local dest=${1:?fetch_tar needs a destination directory}

    fetch_file "$sha" "$file" "${urls[@]}"
    if [[ ! -f "$dest/.source-$sha" ]]; then
        mkdir -p "$dest"
        tar xf "$file" --strip-components=1 -C "$dest"
        touch "$dest/.source-$sha"
    fi
}

echo "=== fetching pinned artifacts into $dl_cache ==="

DJGPP_SHA=8464f17017d6ab1b2bb2df4ed82357b5bf692e6e2b7fee37e315638f3d505f00
DJGPP_TARBALL=djgpp-linux64-gcc1220.tar.bz2
fetch_tar "$DJGPP_SHA" "$work/djgpp.tar.bz2" \
    "https://github.com/andrewwutw/build-djgpp/releases/download/v3.4/$DJGPP_TARBALL" \
    -- "$work/djgpp"

# SDL 3.4 releases lack the native DOS backend. Pin a tested upstream commit
# with DJGPP support rather than compiling a moving main branch in releases.
# codeload and the plain archive endpoint serve the same bytes, but they are
# listed separately on purpose: if GitHub's codeload edge is unhealthy the
# other one is a different host name.
SDL_SHA=d459e0d684e11e3f861e257811c94ac2585dd153c757c8e7347c98bfdc8dfafd
SDL_COMMIT=61c9109564eefeb5fb84c8c0a69e529cffb065bc
fetch_tar "$SDL_SHA" "$work/sdl.tar.gz" \
    "https://codeload.github.com/libsdl-org/SDL/tar.gz/$SDL_COMMIT" \
    "https://github.com/libsdl-org/SDL/archive/$SDL_COMMIT.tar.gz" \
    -- "$work/sdl"

# Unmodified DPMI host for DOS/FreeDOS. The canonical host is gone; koddos
# mirrors the DJGPP tree, jayschwa's repository republishes the r7 release and
# the author's own site still answers over plain HTTP. All three serve the
# same 71.339 bytes.
CSDPMI_SHA=deacda0488e1cdd7c4a9f32fab45662b34c0ed6b2d7d4d13bc07041b62004a8c
fetch_file "$CSDPMI_SHA" "$work/csdpmi7b.zip" \
    "https://www.delorie.com/pub/djgpp/current/v2misc/csdpmi7b.zip" \
    "https://mirror.koddos.net/djgpp/current/v2misc/csdpmi7b.zip" \
    "https://github.com/jayschwa/cwsdpmi/releases/download/r7/csdpmi7b.zip" \
    "http://sandmann.dotster.com/cwsdpmi/csdpmi7b.zip"

echo "=== artifacts ready ==="

if [[ "$download_only" == "1" ]]; then
    echo "download-only: stopping before the build"
    exit 0
fi

export PATH="$work/djgpp/bin:$PATH"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$work/prefix/lib/pkgconfig"
cc="$work/djgpp/bin/i586-pc-msdosdjgpp-gcc"
if ! "$work/djgpp/bin/i586-pc-msdosdjgpp-ar" --version >/dev/null; then
    echo 'The DJGPP cross tools need Linux libfl.so.2 (libfl2 on Debian/Ubuntu).' >&2
    exit 1
fi
cmake -S "$work/sdl" -B "$work/sdl-build" \
    -DCMAKE_TOOLCHAIN_FILE="$work/sdl/build-scripts/i586-pc-msdosdjgpp.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$work/prefix" \
    -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_AUDIO=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF
cmake --build "$work/sdl-build" --parallel "${JOBS:-4}"
cmake --install "$work/sdl-build"
make -j"${JOBS:-4}" CC="$cc" SDL=3 NO_AUDIO=1 PYTHON=false \
    SDL3_LIBS="$(pkg-config --static --libs sdl3)" \
    BUILD_DIR="$work/game" OUT="$work/minicrft.exe"
# GCC's stubify tool creates a lowercase .exe. Stage exactly one 8.3 filename
# (DOS is case-insensitive) instead of linking straight to an uppercase path.
install -m 755 "$work/minicrft.exe" "$out/MINICRFT.EXE"
rm -f "$out/MINICRFT.exe" "$out/CWSDPMI.SWP"

unzip -p "$work/csdpmi7b.zip" bin/CWSDPMI.EXE > "$out/CWSDPMI.EXE"
unzip -p "$work/csdpmi7b.zip" bin/cwsdpmi.doc > "$out/CWSDPMI.TXT"
cp LICENSE "$out/"
cp "$work/sdl/LICENSE.txt" "$out/SDL-LICENSE.txt"
cp config/freedos/README.md "$out/README.md"
