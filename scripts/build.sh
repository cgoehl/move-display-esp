#!/bin/sh
# Builds the firmware for one board with ESP-IDF v5.4.1 in a container
# (podman or docker) and writes dist/move-display-BOARD.bin, the app image
# Launcher installs.
#   scripts/build.sh [BOARD] [idf.py args...]    (BOARD default: tab5)
# Each board builds in build/BOARD with its own sdkconfig. The image is
# built once from scripts/Containerfile.
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
image=localhost/move-display-esp-idf:5.4.1

board=tab5
if [ $# -gt 0 ] && [ -d "$here/boards/$1" ]; then
    board=$1
    shift
fi

if command -v podman >/dev/null 2>&1; then
    engine=podman
    user="--userns=keep-id"
elif command -v docker >/dev/null 2>&1; then
    engine=docker
    user="--user $(id -u):$(id -g) -e HOME=/tmp"
else
    echo "build.sh: needs podman or docker (or run idf.py with a local ESP-IDF v5.4.1)" >&2
    exit 1
fi

if ! $engine image inspect "$image" >/dev/null 2>&1; then
    $engine build -t "$image" -f "$here/scripts/Containerfile" "$here/scripts"
fi

[ $# -gt 0 ] || set -- build
# shellcheck disable=SC2086 # $user holds several flags
$engine run --rm $user -v "$here:/project:Z" -w /project "$image" \
    idf.py -B "build/$board" -D BOARD="$board" -D SDKCONFIG="build/$board/sdkconfig" "$@"

if [ "$1" = build ]; then
    mkdir -p "$here/dist"
    cp "$here/build/$board/move-display-$board.bin" "$here/dist/move-display-$board.bin"
    ls -l "$here/dist/move-display-$board.bin"
fi
