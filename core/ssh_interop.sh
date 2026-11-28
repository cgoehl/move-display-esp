#!/bin/sh
# The Tab5's ssh start (main/md_ssh_client.c, through pc_ssh) against a
# throwaway sshd and the real daemon from ../move-display-module, set up the
# way the Move is: the key added with `move-display-d --key-add`, which
# writes the restricted forced command. Skipped if there is no sshd.
# Usage: ssh_interop.sh PC_SSH PC_CLIENT DAEMON_SRC_DIR BUILD_DIR
set -eu

pc=$1
client=$2
daemon_src=$3
build=$4
udp=17691

sshd=$(command -v sshd || true)
[ -n "$sshd" ] || [ ! -x /usr/sbin/sshd ] || sshd=/usr/sbin/sshd
if [ -z "$sshd" ]; then
    echo "skip: no sshd installed"
    exit 0
fi

make -s -C "$daemon_src" BUILD="$build/daemon" "$build/daemon/move-display-d"
daemon=$build/daemon/move-display-d
work=$build/ssh-interop
rm -rf "$work"
mkdir -p "$work/state/keys" "$work/home" "$work/card"
head -c 1024 /dev/zero | tr '\0' '\063' >"$work/frame.bin" # 0x33
d() { "$daemon" "$@" --source "$work/frame.bin" --control none --state-dir "$work/state" \
    --ssh-dir "$work/home/.ssh" --port $udp; }

fail=0
check() { # name expected actual
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: want '$2', got '$3'"; fail=1; fi
}

# 1. Our key files, as the Tab5 writes them on first boot.
"$pc" keygen "$work/card"
check "OpenSSH reads our .pub" "256 ECDSA" \
    "$(ssh-keygen -l -f "$work/card/move-display.key.pub" | awk '{print $1, $NF}' | tr -d '()')"
check "OpenSSH reads our private key, same public key" \
    "$(cut -d' ' -f1,2 "$work/card/move-display.key.pub")" "$(ssh-keygen -y -f "$work/card/move-display.key")"
"$pc" keygen "$work/card" 2>/dev/null && check "keygen never overwrites" 1 0 || check "keygen never overwrites" 1 1

# 2. On the "Move": the key added by the daemon, an sshd that reads it.
cp "$work/card/move-display.key.pub" "$work/state/keys/"
d --key-add move-display.key.pub
ssh-keygen -q -t ecdsa -N "" -f "$work/host_ecdsa"
ssh-keygen -q -t ecdsa -N "" -f "$work/other_ecdsa"
port=$((20000 + $$ % 20000))
cat >"$work/sshd_config" <<CFG
Port $port
ListenAddress 127.0.0.1
HostKey $work/host_ecdsa
AuthorizedKeysFile $work/home/.ssh/authorized_keys
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
StrictModes no
PidFile $work/sshd.pid
CFG
# OpenSSH >= 9.8 would lock us out after the deliberate auth failure.
if "$sshd" -t -f "$work/sshd_config" -o PerSourcePenalties=no 2>/dev/null; then
    echo "PerSourcePenalties no" >>"$work/sshd_config"
fi
"$sshd" -D -e -f "$work/sshd_config" 2>"$work/sshd.log" &
sshd_pid=$!
trap 'kill $sshd_pid 2>/dev/null || true; d --stop >/dev/null 2>&1 || true' EXIT
i=0
until ssh-keyscan -p $port 127.0.0.1 >/dev/null 2>&1 || [ $i -ge 50 ]; do sleep 0.1; i=$((i + 1)); done

user=$(id -un)
start() { "$pc" start 127.0.0.1 $port "$user" "$work/card" "$@" | tee -a "$work/pc_ssh.log" | cut -d' ' -f1; }
status() { d --status && echo running || echo stopped; }

# 3. The scenarios of docs/SSH_START.md.
check "first login starts the daemon" started "$(start)"
check "the daemon runs after the session" running "$(status)"
check "known_host written (trust on first use)" "$(cut -d' ' -f1,2 "$work/host_ecdsa.pub")" \
    "$(cat "$work/card/move-display.known_host" | tr -d '\n')"
out=$("$client" 127.0.0.1 $udp 1)
check "frames from the daemon started over ssh" 33 "$(echo "$out" | sed -n 's/.*last=\([0-9a-f]*\).*/\1/p')"
check "second login: already running" running "$(start)"

d --stop
touch "$work/state/stopped"
check "Stop in the tool is honoured" stopped "$(start)"
check "... and the daemon stays off" stopped "$(status)"
rm "$work/state/stopped"

check "pinned host_key that matches" started "$(start "$(cat "$work/host_ecdsa.pub")")"
check "pinned host_key that differs" hostkey_changed "$(start "$(cat "$work/other_ecdsa.pub")")"
cp "$work/card/move-display.known_host" "$work/known_host.good"
cut -d' ' -f1,2 "$work/other_ecdsa.pub" >"$work/card/move-display.known_host"
check "known_host that differs" hostkey_changed "$(start)"
cp "$work/known_host.good" "$work/card/move-display.known_host"

# A TCP port that accepts but never sends a banner: the session times out.
python3 -c 'import socket,time;s=socket.socket();s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);s.bind(("127.0.0.1",'$((port + 1))'));s.listen();c=s.accept();time.sleep(30)' &
mute_pid=$!
sleep 0.3
check "silent server: timed out" timeout "$("$pc" start 127.0.0.1 $((port + 1)) "$user" "$work/card" | cut -d' ' -f1)"
kill $mute_pid 2>/dev/null || true

d --key-remove "$(cut -d' ' -f2 "$work/card/move-display.key.pub")"
check "key removed on the Move: not accepted" auth "$(start)"

kill $sshd_pid
wait $sshd_pid 2>/dev/null || true
check "no sshd: connection refused" refused "$(start)"

[ $fail = 0 ] || { echo "--- pc_ssh"; cat "$work/pc_ssh.log"; echo "--- sshd"; tail -20 "$work/sshd.log"; }
exit $fail
