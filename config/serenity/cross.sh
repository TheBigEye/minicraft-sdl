#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
image="minicraft-serenity-sdk:$(sha256sum config/serenity/Dockerfile | cut -c1-20)"
if [[ ${1:-} == --image-name ]]; then
    printf '%s\n' "$image"
    exit 0
fi
if [[ ${1:-} != --prepare-sdk && -n ${SERENITY_SOURCE_DIR:-} ]]; then
    exec bash config/serenity/build.sh
fi
if ! docker image inspect "$image" >/dev/null 2>&1; then
    docker build -t "$image" -f config/serenity/Dockerfile config/serenity
fi
if [[ ${1:-} == --prepare-sdk ]]; then
    exit 0
fi
exec docker run --rm --user "$(id -u):$(id -g)" -e "JOBS=${JOBS:-4}" \
    -v "$PWD:/work" -w /work "$image" bash config/serenity/build.sh
