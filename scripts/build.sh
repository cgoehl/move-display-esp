#!/bin/sh
# Builds the firmware with ESP-IDF v5.4.1 in a container (podman or docker)
# and writes dist/move-display-tab5.bin, the app image Launcher installs.
# Extra arguments go to idf.py (default: build). The image is built once
# from scripts/Containerfile.
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
image=localhost/move-display-tab5-idf:5.4.1

if command -v podman >/dev/null 2>&1; then
    engine=podman
    user="--userns=keep-id"
elif command -v docker >/dev/null 2>&1; then
    engine=docker
    user="--user $(id -u):$(id -g) -e HOME=/tmp"
else
    echo "build.sh: needs podman or docker (or run idf.py build with a local ESP-IDF v5.4.1)" >&2
    exit 1
fi

if ! $engine image inspect "$image" >/dev/null 2>&1; then
    $engine build -t "$image" -f "$here/scripts/Containerfile" "$here/scripts"
fi

[ $# -gt 0 ] || set -- build
# shellcheck disable=SC2086 # $user holds several flags
$engine run --rm $user -v "$here:/project:Z" -w /project "$image" idf.py "$@"

if [ "$1" = build ]; then
    mkdir -p "$here/dist"
    cp "$here/build/move-display-tab5.bin" "$here/dist/move-display-tab5.bin"
    ls -l "$here/dist/move-display-tab5.bin"
fi
