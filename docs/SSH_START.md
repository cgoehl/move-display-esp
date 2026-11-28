# Concept: the Tab5 starts the daemon over ssh

Status: **implemented** (Tab5 firmware, move-display-module daemon and
tool), tested on the PC against a real sshd (`make -C core ssh-interop`
here, `make -C daemon test` in move-display-module). Not yet run on a Tab5
with a Move; see "To check on the hardware" at the end.

## Goal

Switch on the Tab5 and the mirror starts, without opening the Move Display
tool first and however the Move was booted (Schwung, or straight into a
standalone such as Movy). The Move gets no autostart of its own: the
receiver starts the daemon when it wants a picture.

## Facts this rests on (checked on a Move, Schwung 1.9.4)

- The Move runs **OpenSSH 8.9**, key login only (`PasswordAuthentication
  no`). Keys are read from `/data/authorized_keys` (what the Move's web page
  writes) **and** from each user's `~/.ssh/authorized_keys`.
- `PermitRootLogin yes`, and `/data/authorized_keys` applies to every user,
  root included. A key added through the web page is a root key.
- `ableton`'s home is `/data/UserData` (owner `ableton`, mode 755), so its
  own file is `/data/UserData/.ssh/authorized_keys`. It does not exist yet.
- Host keys: RSA, ECDSA and Ed25519.
- Booted straight into Movy, `movy-host` writes its screen to
  `/dev/shm/schwung-display-live` (seen: the segment held Movy's knob page),
  but Schwung's shim never runs, so `/dev/shm/schwung-control` (the mirror
  switch) does not exist. With `--control none` the daemon mirrored Movy to
  the Tab5.
- `move-display-d --start` is idempotent (exit 0 if already running) and
  detaches itself, so it survives the ssh session ending.

## Design

### 1. The key

- On boot, if `move-display.key` is missing from the SD card's root, the
  receiver generates a key pair and writes `move-display.key` (private) and
  `move-display.key.pub` (one `authorized_keys` line, comment
  `move-display-<board>`, e.g. `move-display-tab5`).
- Type **ECDSA P-256**: ESP-IDF's mbedTLS generates and signs it (with the
  P4's ECC hardware), and every candidate ssh library supports it. Ed25519
  is not available with the mbedTLS backend of libssh2.
- The private key is a PEM `EC PRIVATE KEY` (SEC1), which OpenSSH reads
  too (`ssh -i move-display.key ableton@move.local` tests it from a PC).
  If only the `.pub` is missing, it is written again from the key.
- These files are written create-only (`O_EXCL`, `hal_storage_write_new`):
  nothing on the card is ever replaced. The constraint in CONCEPT.md
  ("writes nothing") becomes "writes its own key files once, nothing
  else"; Launcher and other apps are not affected. If the key cannot be
  written (or `move-display.key` is not a P-256 key), ssh start is off and
  the Tab5 works as before.
- While the key is not yet accepted by the Move, the status screen says so:
  `ssh: publickey denied` / `add key on the Move`.

### 2. Adding it to the Move

The public key goes into **`ableton`'s own** `authorized_keys`, never into
`/data/authorized_keys` (that would make the SD card a root key), with
OpenSSH's `restrict` and a forced command:

```
restrict,command="/data/UserData/schwung/modules/tools/move-display/move-display-d --start --auto" ecdsa-sha2-nistp256 AAAA… move-display-tab5
```

Whoever holds the key can start the daemon and nothing else: no shell, no
pty, no forwarding; the command the client asks for is ignored.

How it gets there, in order of preference:

1. **The tool installs it.** The user copies `move-display.key.pub` to the
   Move with Schwung Manager's file browser (`:7700/files`) into
   `/data/UserData/move-display/keys/`. The Move Display tool shows "New
   receiver key" and on a jog click writes the line above (creating `.ssh`
   with mode 700 and the file with mode 600, other lines kept) and removes
   the file from `keys/`. Remove: Keys → select the key → click → confirm.
   The tool has no directory listing and `host_system_cmd` returns only an
   exit code, so the file work is done by the daemon binary:
   `--keys` (writes `keys.json`), `--key-add FILE`, `--key-remove BASE64`.
   A key file must be one `type base64 [comment]` line with no options of
   its own, and its blob must be of the type it names.
2. **By hand**, for development: `scripts/add-receiver-key.sh
   move-display.key.pub` in move-display-module, which copies the file and
   runs `--key-add` over ssh.

### 3. The Move's host key

The Tab5 must not sign in to whatever answers as `move.local`.

- The Tab5 offers only `ecdsa-sha2-nistp256` as host key type, so there
  is exactly one key to compare.
- **Trust on first use:** on the first successful connection (the forced
  command ran) the Tab5 stores the Move's ECDSA host key in
  `move-display.known_host` on the card (a third file, written once, one
  `ecdsa-sha2-nistp256 AAAA…` line). An unreadable file turns ssh start
  off rather than learning a new key.
- On a later mismatch it does not log in and shows `ssh: host key changed`
  / `del .known_host on SD`, and does not try again until reset. A Move firmware update that regenerates host keys
  needs that one step.
- Optional: `host_key = ecdsa-sha2-nistp256 AAAA…` in `move-display.cfg`
  pins the key up front (`ssh-keyscan -t ecdsa move.local` output can be
  pasted as it is, host name included); then nothing is learned or
  written.

### 4. When the Tab5 connects

- Only once Wi-Fi is up and the Move's address is known, and only if
  `move-display.key` exists.
- Trigger: HELLOs sent for **3 s** with no FRAME and no STATUS back (the
  daemon is not running). A `NO_SOURCE` status means the daemon runs; no
  ssh then.
- After a start attempt wait for frames. If none: back off 10 s, 30 s,
  then every 60 s, with the result on the status screen below
  `udp 7690: no reply`. Any FRAME or STATUS clears the back-off.

  | result | screen |
  |---|---|
  | attempt running | `ssh port 22:` / `connecting` |
  | TCP RST (lwIP: `ECONNRESET`, Linux: `ECONNREFUSED`) | `ssh port 22:` / `connection refused` (the host is there, sshd is not) |
  | connect or session timeout (10 s) | `ssh port 22:` / `connection timed out` |
  | `EHOSTUNREACH`, `ENETUNREACH` | `ssh port 22:` / `no route to host` |
  | connected, then the socket broke | `ssh: connection lost` |
  | key exchange failed, no ECDSA host key | `ssh: handshake failed` |
  | publickey not accepted | `ssh: publickey denied` / `add key on the Move` |
  | host key differs | `ssh: host key changed` / `del .known_host on SD` |
  | forced command: `started` / `running` | `ssh: daemon started` / `ssh: daemon running` |
  | forced command: `stopped` | `ssh: daemon stopped` / `(Start in the tool)` |
  | forced command: `failed` | `ssh: daemon failed` / `(see daemon.log)` |
  | anything else | `ssh: error (see log)` |
- One connection at a time, in its own task so HELLOs keep going; the
  session ends as soon as the forced command returns. Timeout 10 s.
- `--start --auto` prints one word, which the Tab5 reads from the channel:
  `started`, `running` (exit 0), `stopped` (exit 0, see 5), `failed`
  (exit 1, the daemon could not start).

### 5. "Stop" in the tool must stay stopped

Without this, the Tab5 would restart the daemon seconds after the user
stopped it.

- The tool's **Stop** writes `/data/UserData/move-display/stopped` (before
  stopping, so a receiver cannot slip in between); its **Start** removes
  it.
- `--start --auto` (only the ssh key uses `--auto`) exits 0 without
  starting when that file exists, and prints `stopped`. The Tab5 then shows
  `ssh: daemon stopped` / `(Start in the tool)` and retries only every
  60 s.
- The file lives on `/data`, so a deliberate Stop survives a reboot; the
  receiver starts the daemon again only after Start in the tool.
- A Move shutdown also makes the daemon send `STOPPING`, so the receiver
  cannot use `STOPPING` to tell "user stopped" from "reboot"; the file
  decides, not the protocol.

### 6. The mirror switch when Schwung is not running

- Today a missing control segment means "mirror off" (`SOURCE_STALE`, and
  `NO_SOURCE` after 2 s). Under a direct Movy boot that segment never
  exists, so the Tab5 would show `daemon: no source` although Movy publishes
  frames.
- Change: **missing control segment = on**; only an explicit 0 at offset 33
  means off. Under Schwung the segment always exists, so nothing changes
  there. Movy reads Mirror Display from `features.json` itself, so switching
  it off still stops its frames.
- PROTOCOL.md's `SOURCE_STALE` text ("mirror switch off, or segment
  missing") becomes "mirror switch off, or source segment missing". Same
  flag, same meaning for receivers: no version bump.

## Changes per repo

| repo | change |
|---|---|
| move-display-module | PROTOCOL.md wording (section 6), ARCHITECTURE.md; daemon: missing control = on, `--start --auto` honours `stopped`; tool: Stop/Start write/remove `stopped`, add/list/remove receiver keys; `scripts/add-receiver-key.sh`; docs |
| move-display-esp (then -tab5) | ssh client, key generation, known host, trigger and back-off, status texts, `host_key` setting; CONCEPT.md constraint and install steps |

## The ssh library

**libssh2 1.11.1** with its mbedTLS backend (ESP-IDF's mbedTLS 3.6.2),
vendored in `components/libssh2` (BSD-3-Clause). ECDSA P-256 user keys, the
ECDSA host key and `ecdh-sha2-nistp256` key exchange all work with that
backend. Cost: about 68 KB of flash for libssh2 itself; the image is
948 KB, 70% of the smallest app partition free.

One libssh2 bug had to be patched: loading an ECDSA key from memory left
the byte after the PEM unset, and mbedTLS parses PEM only if that byte is
NUL, so logins failed at random. See `components/libssh2/README.md`.

`main/md_ssh_client.c` (keygen, one login) uses no ESP-IDF API, so
`make -C core ssh-interop` builds it on the PC with the same libssh2 and
mbedTLS 3.6.2 and runs it against a throwaway OpenSSH server set up by
`move-display-d --key-add`: first login and trust on first use, frames from
the daemon it started, `running`, `stopped`, pinned and changed host keys,
key removed, no server.

## Open

- Under stock Move (no shim, no standalone that publishes) the daemon starts
  but has no picture; the Tab5 shows `daemon: no source`.
- Under Schwung with Mirror Display off, a daemon started over ssh has no
  source (only the tool's Start switches Mirror Display on); the Tab5 shows
  `daemon: no source` / `Mirror Display off?`.

## To check on the hardware

- Handshake time on the P4 (it happens once per daemon start); the log line
  `ssh: started: … (N ms)` shows it.
- The Move's OpenSSH 8.9 with `StrictModes` accepts the key from
  `/data/UserData/.ssh/authorized_keys` as written by the tool.
- The daemon started over ssh survives the session (it detaches with
  `setsid`; checked on the PC) and runs on cores 0–2.
