# Concept: the Tab5 starts the daemon over ssh

Status: **proposal**, nothing built yet.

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
  Tab5 generates a key pair and writes `move-display.key` (private) and
  `move-display.key.pub` (one `authorized_keys` line, comment
  `move-display-tab5`).
- Type **ECDSA P-256**: ESP-IDF's mbedTLS generates and signs it (with the
  P4's ECC hardware), and every candidate ssh library supports it. Ed25519
  is not available with the mbedTLS backend of libssh2.
- These two files are the only SD writes, and only on first boot. The
  constraint in CONCEPT.md ("writes nothing") becomes "writes its own key
  files once, nothing else"; Launcher and other apps are not affected.
- While the key is not yet accepted by the Move, the status screen says so:
  `add move-display.key.pub` / `to the Move (README)`.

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
   `/data/UserData/move-display/keys/`. The Move Display tool shows "new
   receiver key: add?" and on a jog click writes the line above (creating
   `.ssh` with mode 700 and the file with mode 600). Remove: the tool lists
   added keys and deletes a line on request.
2. **By hand**, for development: `scripts/add-receiver-key.sh
   move-display.key.pub` in move-display-module, which does the same over
   ssh.

### 3. The Move's host key

The Tab5 must not sign in to whatever answers as `move.local`.

- **Trust on first use:** on the first successful connection the Tab5
  stores the Move's ECDSA host key in `move-display.known_host` on the card
  (a third file, written once).
- On a later mismatch it does not connect and shows `Move's ssh key
  changed` / `delete move-display.known_host`. A Move firmware update that
  regenerates host keys needs that one step.
- Optional: `host_key = ecdsa-sha2-nistp256 AAAA…` in `move-display.cfg`
  pins the key up front (from `ssh-keyscan -t ecdsa move.local`); then
  nothing is learned or written.

### 4. When the Tab5 connects

- Only once Wi-Fi is up and the Move's address is known, and only if
  `move-display.key` exists.
- Trigger: HELLOs sent for **3 s** with no FRAME and no STATUS back (the
  daemon is not running). A `NO_SOURCE` status means the daemon runs; no
  ssh then.
- After a start attempt wait 5 s for frames. If none: back off 10 s, 30 s,
  then every 60 s, with the reason on the status screen (`ssh: key not
  accepted`, `ssh: no answer`, `host key changed`).
- One connection at a time; the session ends as soon as the forced command
  returns.

### 5. "Stop" in the tool must stay stopped

Without this, the Tab5 would restart the daemon seconds after the user
stopped it.

- The tool's **Stop** writes `/data/UserData/move-display/stopped`; its
  **Start** removes it.
- `--start --auto` (only the ssh key uses `--auto`) exits 0 without
  starting when that file exists. The Tab5 then shows `stopped on the Move`
  and retries only every 60 s.
- The file lives on `/data`, so a deliberate Stop survives a reboot; the
  receiver starts the daemon again only after Start in the tool.
- A Move shutdown also makes the daemon send `STOPPING`, so the receiver
  cannot use `STOPPING` to tell "user stopped" from "reboot"; the file
  decides, not the protocol.

### 6. The mirror switch when Schwung is not running

- Today a missing control segment means "mirror off" (`SOURCE_STALE`, and
  `NO_SOURCE` after 2 s). Under a direct Movy boot that segment never
  exists, so the Tab5 would show "no signal" although Movy publishes frames.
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
| move-display | PROTOCOL.md wording (section 6); ARCHITECTURE.md already says so |
| move-display-module | daemon: missing control = on, `--start --auto` honours `stopped`; tool: Stop/Start write/remove `stopped`, add/list/remove receiver keys; `scripts/add-receiver-key.sh`; docs |
| move-display-tab5 | ssh client, key generation, known host, trigger and back-off, status texts, `host_key` setting; CONCEPT.md constraint and install steps |

## Open

- **ssh library.** libssh2 (BSD licence, mbedTLS backend, ports for ESP-IDF
  exist) is the first choice. wolfSSH supports ESP-IDF officially but is
  GPLv3 or commercial. To check: libssh2's mbedTLS backend with ECDSA user
  keys and an ECDSA host key, and flash/RAM cost on the P4 (expected
  100–200 KB of flash).
- Handshake time on the P4 (expected well under a second; it happens once
  per daemon start).
- The ESP32-C3/C6 OLED firmware (Rust `no_std`) has no realistic ssh client;
  it keeps relying on the tool or on a Tab5 having started the daemon.
- Under stock Move (no shim, no standalone that publishes) the daemon starts
  but has no picture; the Tab5 shows "no signal", as today.
