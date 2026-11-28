# CLAUDE.md

ESP-IDF firmware that shows the Ableton Move's screen, received from the
move-display-d daemon over Wi-Fi, on boards behind a HAL
(`components/md_hal/hal.h`, one directory per board in `boards/`; the
M5Stack Tab5 first).

- `docs/CONCEPT.md`: the design and the HAL. Read it first.
- `boards/<board>/README.md`: that board's hardware facts and constraints.
- The protocol contract is move-display-module's `docs/PROTOCOL.md`
  (`../move-display-module`, upstream `cgoehl/move-display-module`). Change
  it there first. Its `docs/ARCHITECTURE.md` says why Wi-Fi, UDP and whole
  frames; do not reopen USB-A MIDI or draw-command interception without new
  facts. `core/protocol.h` is a verbatim copy of the daemon's
  `daemon/protocol.h` there; `make -C core check-protocol` diffs them.

## Hard rules

- **Ship an app image only; never write the flash** (boards are shared,
  the Tab5 through Launcher): no NVS (`WIFI_STORAGE_RAM`, no
  `nvs_flash_init`), no `otadata`, no `esp_ota_*`, no coredump to flash. No
  data partitions. On storage, write only our own ssh files
  (`move-display.key`, `.key.pub`, `.known_host`) and the AP password
  (`move-display.ap`), create-only
  (`hal_storage_write_new`), never anything else.
- **`main/` uses only `hal.h`** for hardware. Board code stays in
  `boards/<board>/board`; a board never reaches into `main/`.
- **Tab5: never reflash the ESP32-C6.** Its stock esp-hosted slave is
  v1.4.1; keep `esp_hosted` 1.4.0, `esp_wifi_remote` 0.8.5 and ESP-IDF
  v5.4.1 (`boards/tab5/board/idf_component.yml`, `boards/tab5/dependencies.lock`)
  unless a change is shown to work with that slave.
- The component is `md_hal`, not `hal`: ESP-IDF has its own `hal`, and a
  component of that name replaces it.
- Move-side changes belong in move-display-module (and PROTOCOL.md first).
  The ssh start (`docs/SSH_START.md`) relies on its `--start --auto` forced
  command; `make -C core ssh-interop` runs against it.

## Conventions

- C11. snake_case. Wire data through `protocol.h`'s explicit little-endian
  helpers; `_Static_assert` on every wire size.
- Logic without hardware lives in `core/` (libc only) and is tested on the
  PC; `main/` and the boards are thin ESP-IDF glue.
- Build and test: `scripts/build.sh <board>`, `make -C core test interop
  ssh-interop check-protocol`.
- Vendored third-party code keeps its licence header and says where it came
  from. `components/libssh2` is libssh2 1.11.1 with one local patch, listed
  in its README.
- `main/md_ssh_client.c` uses no ESP-IDF API (libssh2, mbedTLS, BSD
  sockets), so the PC interop test builds the same file.
