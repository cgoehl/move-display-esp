# CLAUDE.md

Firmware for the M5Stack Tab5 (ESP32-P4) that shows the Ableton Move's
screen, received from the move-display-d daemon over Wi-Fi.

- `docs/CONCEPT.md`: the design and the hardware facts. Read it first.
- The protocol contract is move-display-module's `docs/PROTOCOL.md`
  (`../move-display-module`, upstream `cgoehl/move-display-module`). Change
  it there first. Its `docs/ARCHITECTURE.md` says why Wi-Fi, UDP and whole
  frames; do not reopen USB-A MIDI or draw-command interception without new
  facts. `core/protocol.h` is a verbatim copy of the daemon's
  `daemon/protocol.h` there; `make -C core check-protocol` diffs them.

## Hard rules

- **Coexist with Launcher.** Ship an app image only. Never write the flash:
  no NVS (`WIFI_STORAGE_RAM`, no `nvs_flash_init`), no `otadata`, no
  `esp_ota_*`, no coredump to flash. No data partitions. On the SD card,
  write only our own ssh files (`move-display.key`, `.key.pub`,
  `.known_host`), create-only (`board_sd_write_new`), never anything else.
- **Never reflash the ESP32-C6.** Its stock esp-hosted slave is v1.4.1; keep
  `esp_hosted` 1.4.0, `esp_wifi_remote` 0.8.5 and ESP-IDF v5.4.1 unless a
  change is shown to work with that slave.
- Move-side changes belong in move-display-module (and PROTOCOL.md first).
  The ssh start (`docs/SSH_START.md`) relies on its `--start --auto` forced
  command; `make -C core ssh-interop` runs against it.

## Conventions

- C11. snake_case. Wire data through `protocol.h`'s explicit little-endian
  helpers; `_Static_assert` on every wire size.
- Logic without hardware lives in `core/` (libc only) and is tested on the
  PC; `main/` is thin ESP-IDF glue.
- Vendored third-party code keeps its licence header and says where it came
  from. `components/libssh2` is libssh2 1.11.1 with one local patch, listed
  in its README.
- `main/md_ssh_client.c` uses no ESP-IDF API (libssh2, mbedTLS, BSD
  sockets), so the PC interop test builds the same file.
