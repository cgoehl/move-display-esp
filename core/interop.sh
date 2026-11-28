#!/bin/sh
# Runs this repo's receiver logic (pc_client) against the real move-display-d
# daemon, built from ../move-display-module into our own build directory.
# Usage: interop.sh PC_CLIENT DAEMON_SRC_DIR BUILD_DIR
set -eu

client=$1
daemon_src=$2
build=$3
port=17690

make -s -C "$daemon_src" BUILD="$build/daemon" "$build/daemon/move-display-d"
daemon=$build/daemon/move-display-d
work=$build/interop
rm -rf "$work"
mkdir -p "$work/state"
src=$work/frame.bin

# In place (same inode, no truncation): the daemon keeps the file mapped.
fill() { head -c 1024 /dev/zero | tr '\0' "\\$1" | dd of="$src" conv=notrunc status=none; }

fill 021 # 0x11
"$daemon" --run --source "$src" --control none --state-dir "$work/state" --port $port &
dpid=$!
trap 'kill $dpid 2>/dev/null || true' EXIT
sleep 0.3

fail=0
check() { # name expected actual
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: want $2, got $3"; fail=1; fi
}

# 1. First frame at once, then a change.
out=$work/run1.txt
"$client" 127.0.0.1 $port 2 "$work/last.ppm" >"$out" &
cpid=$!
sleep 0.8
fill 042 # 0x22
wait $cpid
cat "$out"
draws=$(sed -n 's/.*draws=\([0-9]*\).*/\1/p' "$out")
check "frame on hello, then the change (2 draws)" 2 "$draws"
check "last frame is the changed one" 22 "$(sed -n 's/.*last=\([0-9a-f]*\).*/\1/p' "$out")"
check "PPM written (1280x720)" "P6 1280 720 255" "$(head -c 15 "$work/last.ppm")"

# 2. Daemon stops: the client sees STOPPING.
out=$work/run2.txt
"$client" 127.0.0.1 $port 2 >"$out" &
cpid=$!
sleep 0.5
kill -TERM $dpid
wait $dpid || true
wait $cpid
cat "$out"
check "STOPPING received" 1 "$(sed -n 's/.*stopped=\([0-9]*\).*/\1/p' "$out")"

exit $fail
