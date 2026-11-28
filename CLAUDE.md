# CLAUDE.md

Firmware for the M5Stack Tab5 (ESP32-P4) that shows the Ableton Move's
screen, received from the move-display daemon over Wi-Fi.

- `docs/CONCEPT.md`: the design and the hardware facts. Read it first.
- The protocol contract is move-display's `docs/PROTOCOL.md`
  (`../move-display`, upstream `cgoehl/move-display`). Change it there first.
  `core/protocol.h` is a verbatim copy of the daemon's `daemon/protocol.h`
  in `../move-display-module` (upstream `cgoehl/move-display-module`);
  `make -C core check-protocol` diffs them.

## Hard rules

- **Coexist with Launcher.** Ship an app image only. Never write the flash:
  no NVS (`WIFI_STORAGE_RAM`, no `nvs_flash_init`), no `otadata`, no
  `esp_ota_*`, no coredump to flash. No data partitions. Never write to the
  SD card.
- **Never reflash the ESP32-C6.** Its stock esp-hosted slave is v1.4.1; keep
  `esp_hosted` 1.4.0, `esp_wifi_remote` 0.8.5 and ESP-IDF v5.4.1 unless a
  change is shown to work with that slave.
- Nothing on the Move side may change for this repo; it is one more client.

## Conventions

- C11. snake_case. Wire data through `protocol.h`'s explicit little-endian
  helpers; `_Static_assert` on every wire size.
- Logic without hardware lives in `core/` (libc only) and is tested on the
  PC; `main/` is thin ESP-IDF glue.
- Vendored third-party code keeps its licence header and says where it came
  from.
