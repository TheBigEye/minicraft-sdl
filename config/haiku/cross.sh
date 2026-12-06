#!/usr/bin/env bash
# Call from Linux x86-64 with Docker; use the modern x86 (GCC13) SDK.
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ -n ${HAIKU_X86_SDK:-} ]]; then
    exec bash config/haiku/build-x86.sh
fi
exec docker run --rm --user "$(id -u):$(id -g)" -e "JOBS=${JOBS:-4}" \
    -v "$PWD:/work" -w /work \
    ghcr.io/haiku/cross-compiler@sha256:f7b1ff813795c133d9f1c6a71df97aaa0e36a0a7107a02be8b277871d82cee07 \
    bash config/haiku/build-x86.sh
