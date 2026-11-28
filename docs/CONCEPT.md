# Concept: the Move's screen on the M5Stack Tab5

The Tab5 is the receiver for the `move-display-d` daemon from
[move-display-module](https://github.com/cgoehl/move-display-module). It shows the Move's 128×64 screen full
screen on the Tab5's 5" 1280×720 panel.

The wire protocol is defined in move-display-module's
[`docs/PROTOCOL.md`](https://github.com/cgoehl/move-display-module/blob/main/docs/PROTOCOL.md) (v1); why it is
Wi-Fi, UDP and whole frames is its
[`docs/ARCHITECTURE.md`](https://github.com/cgoehl/move-display-module/blob/main/docs/ARCHITECTURE.md). This repo
implements the client rules and the ssh start; Move-side changes go to
move-display-module. The daemon serves up to 4 clients, so several Tab5s
can mirror at the same time.

## Constraints

1. **Coexist with M5 Launcher and other firmware.** The Tab5 is shared with
   other apps through [Launcher](https://github.com/bmorcelli/Launcher). We
   ship a plain ESP-IDF **app image** that Launcher installs from the SD card
   into one of its app partitions. The firmware:
   - needs no partition of its own (no NVS namespace, no SPIFFS, no data
     partition) and keeps its settings on the SD card;
   - never writes the flash: no NVS writes (Wi-Fi config storage is
     `WIFI_STORAGE_RAM`, `nvs_flash_init` is never called), no `otadata`,
     no `esp_ota_*` calls, no coredump to flash;
   - leaves the SD card as it was, except for its own ssh files: on first
     boot it creates `move-display.key` and `move-display.key.pub`, and
     after the first login `move-display.known_host` (create-only, each
     once; see [SSH_START.md](SSH_START.md)).
2. **The Wi-Fi co-processor is not reflashed.** The Tab5's ESP32-C6 runs
   M5Stack's stock esp-hosted slave (`ESP32C6-WiFi-SDIO-Interface-V1.4.1`).
   The host side pins the component versions that M5Stack's own user demo
   ships with that slave: `espressif/esp_hosted` **1.4.0** and
   `espressif/esp_wifi_remote` **0.8.5**, on ESP-IDF **v5.4.1**. Changing
   any of these is a compatibility decision, not a routine update.

## Hardware

| Part | Detail | Source |
|---|---|---|
| SoC | ESP32-P4 (2× RISC-V 360/400 MHz), 32 MB PSRAM, 16 MB flash | M5Stack |
| Wi-Fi | ESP32-C6 over SDIO: CLK 12, CMD 13, D0–D3 11/10/9/8, reset 15 | M5 user demo sdkconfig, Launcher board file |
| Panel | 720×1280 portrait, MIPI-DSI 2 lanes, RGB565 | M5 BSP |
| Panel controller | **two variants:** ILI9881C (touch GT911) or ST7123 (touch ST7123 at I2C 0x55) | M5 BSP detects by probing touch |
| DSI PHY power | on-chip LDO 3, 2500 mV | M5 BSP |
| Backlight | GPIO 22, LEDC PWM | M5 BSP |
| I2C (system) | SDA 31, SCL 32; IO expanders PI4IOE5V6408 at 0x43, 0x44 | M5 BSP |
| IO expander 0x43 | P4 LCD reset, P5 touch reset (and speaker, ext 5 V, camera) | M5 BSP |
| IO expander 0x44 | P0 Wi-Fi (C6) power enable, P3 USB 5 V | M5 BSP |
| microSD | SPI mode: CS 42, SCK 43, MISO 39, MOSI 44; IO power on-chip LDO 4 (3.3 V) | Launcher board file, M5 BSP |

The panel controller variant is detected at boot the way the M5 BSP does it:
a GT911 answering on I2C means ILI9881C, the ST7123 touch at 0x55 means
ST7123.

## Firmware

**C on ESP-IDF v5.4.1.** ESP-IDF has drivers for MIPI-DSI and the
esp-hosted SDIO link (the Rust `no_std` HALs do not), and M5Stack's own code
(BSP, panel init sequences) is C. The protocol header is the
daemon's `protocol.h`, copied unchanged.

Layout:

- `core/`: everything without hardware, plain C11, tested on the PC
  (`make -C core test`):
  - `protocol.h`: copied from move-display-module `daemon/protocol.h`
  - `md_receiver`: the client rules (HELLO pacing, session/seq acceptance,
    refresh skipping, no-signal timeout), testable without a clock
  - `md_cfg`: the config-file parser
  - `md_render`: 128×64 page layout → rotated, scaled RGB565 panel buffer
  - `md_text`: status screens, drawn into a 128×64 frame
  - `md_ssh`: base64, the public key line, host key lines
  - `md_sshstart`: when to start the daemon over ssh, back-off, status text
- `main/`: ESP-IDF glue: board bring-up, panel, SD card, Wi-Fi, the mirror
  task, the ssh task (`ssh_start.c`), and `md_ssh_client.c` (libssh2 and
  mbedTLS only, also built on the PC: `make -C core ssh-interop`)
- `components/libssh2/`: libssh2 1.11.1 with its mbedTLS backend, vendored
  (BSD-3-Clause)
- `main/panel/`: the two panel drivers' init sequences and the ST7123
  driver, vendored from M5Stack/Espressif (Apache-2.0)

## Picture

- **Landscape**, full screen, aspect ratio kept, nearest neighbour. The
  largest integer scale that fits 1280×720 is **10** (720/64 = 11.25), so the
  image is 1280×640 with 40 px bars above and below, in the background
  colour.
- The panel is portrait, so every frame is rotated while it is scaled. That
  is cheap: each of the 128 source columns becomes one 720-pixel panel row,
  computed once and copied 10 times (1280 `memcpy`s of 1440 bytes per frame).
  The PPA (pixel accelerator) is not needed.
- **Two framebuffers** in PSRAM. A frame is drawn into the hidden one, which
  is then shown at the next refresh: no tearing.
- **Colours:** foreground and background are configurable (default white on
  black).
- **Status screens** (no SD card, bad config, Wi-Fi, name resolution, no
  reply) are drawn into a 128×64 frame with a 6×10 font and shown
  through the same path as the Move's frames, so they look like the Move's
  own screen. They say what failed on which layer, in the usual system
  terms, one line each:

  | situation | screen |
  |---|---|
  | joining Wi-Fi | `Wi-Fi: connecting`, `Wi-Fi: AP not found`, `Wi-Fi: auth failed` or `Wi-Fi: reason N` (the driver's disconnect reason); the SSID |
  | looking up the Move | `resolving` / host, then host / `name not resolved` (retried every second) |
  | resolved, no picture | host; its address; `udp 7690: waiting` for the first 3 s, then `udp 7690: no reply`; below it the ssh start (see SSH_START.md) |
  | daemon has nothing to send | host; address; `daemon: no source` / `Mirror Display off?` |
  | daemon stopped | host; address; `daemon sent STOPPING` |

  UDP cannot report "refused" here: lwIP does not pass ICMP port
  unreachable to UDP sockets, so a Move without the daemon and a Move that
  is off both read `no reply`. The ssh start's TCP connect tells them apart
  (`connection refused` means the host is there).

## Settings: `move-display.cfg` on the SD card

Read once at boot; change the file and reset to apply. Plain `key = value`
lines. A line starting with `#` is a comment, and so is the rest of a line
after whitespace followed by `#` (so `fg = #ffffff` is a colour, not a
comment). Values may be put in double quotes to keep leading or trailing
spaces or a ` #`.

```ini
ssid = "My Network"
pass = "password"      # empty or missing: open network
host = move.local       # mDNS name or IPv4 address of the Move
rotation = 180          # 180 (default) or 0: which side the USB port is on
fg = #ffffff            # pixel colour
bg = #000000            # background colour
brightness = 80         # 1..100, as seen (exponential: 80 is about 26 % of full)
dim_after = 60          # seconds without a picture before dimming; 0 = never
dim_brightness = 10     # while dimmed, same scale; 0 = off
host_key = ecdsa-sha2-nistp256 AAAA…   # optional: pin the Move's ssh host key
```

Only `ssid` is required. Unknown keys and bad values are errors, shown on the
screen with the line number, so a typo does not go unnoticed.

The password is stored in plain text on the card. That is the trade-off of
setting up without a console or a UI; it is the same as Launcher's own SD
files.

The card is read in SPI mode and released again before Wi-Fi starts, as
Launcher does on the Tab5. Nothing else uses it.

## Network

- Wi-Fi station via `esp_wifi_remote`, power saving off
  (`esp_wifi_set_ps(WIFI_PS_NONE)`, PROTOCOL.md client rule 5), reconnect
  forever.
- The Move is found by name with lwIP's built-in mDNS lookup
  (`getaddrinfo("move.local")`), or the configured IPv4 address is used as
  is. After 10 s without a reply a name is looked up again (DHCP may have
  moved the Move).
- One UDP socket, HELLO every 1000 ms with the client name
  `move-display-tab5`, frames drawn as soon as they arrive (newest wins).
- When HELLOs get no answer for 3 s, the daemon is started over ssh with a
  key that can only do that, then retried after 10 s, 30 s and every 60 s.
  See [SSH_START.md](SSH_START.md).

## Power

The backlight dims to `dim_brightness` after `dim_after` seconds without a
signal and comes back with the first frame. No sleep modes in v1.

## Touch: the backlight only

| gesture | does |
|---|---|
| swipe up / down, anywhere | brightness follows the finger: 540 px of travel is the whole range, level 1–100 |
| double tap | backlight off, or back on |
| any touch | wakes a dimmed backlight for `dim_after` seconds |

Levels are brightness as seen: the eye sees ratios, so the light is
exponential in the level, the same factor (about 7 %) per step, from
0.125 % of full at 1 to full at 100 (`md_light_split`):

| level | 1 | 10 | 30 | 50 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|
| light, % of full | 0.13 | 0.23 | 0.9 | 3.4 | 13 | 26 | 51 | 100 |

The backlight is set in 0.01 % steps (12-bit PWM) and carries the light
down to 0.5 %; below that (levels 1 to about 20) it stays at 0.5 % and the
picture's colours dim instead, to 25 % of `fg`/`bg`. A backlight at a few
percent is still bright, and much lower the LED is not reliable.
`brightness` and `dim_brightness` use the same levels.

The level lasts until reset; `brightness` in `move-display.cfg` stays the
start value (the firmware never rewrites the settings file).

- Controllers: GT911 (at 0x14 or 0x5D) on the ILI9881C variant, ST7123
  (0x55) on the other, found by the same probe that picks the panel. The
  drivers are Espressif's `esp_lcd_touch_gt911` 1.1.3 and
  `esp_lcd_touch_st7123` 1.0.0, the versions (and hashes) of M5Stack's
  user demo. Polled every 20 ms, no interrupt line.
- The GT911 is woken on every start as M5GFX does it (INT, GPIO 23, low
  58 ms, high 2 ms, then input). Launcher leaves it asleep, and asleep it
  still answers I2C, with an empty configuration (version 0, 0×0) and never
  a touch. LCD and touch also get a reset pulse through IO expander 1.
- Coordinates are panel pixels (portrait 720×1280, no swap or mirror, as
  the BSP sets them); `md_view_from_panel` turns them into the landscape
  view for `rotation` 0 or 180, the inverse of `md_render`'s mapping, so
  "up" is up as you look at it. `core/md_gesture` does the rest and is
  tested on the PC.

### Why not control the Move

Touch as a jog wheel or buttons would need the Move to accept input, and
that depends on which program owns the Move's hardware: whoever has
`/dev/ablspi0.0` open gets the pads, buttons and jog (MIDI over SPI from the
XMOS) and draws the screen.

| boot | owns SPI | a way to inject input |
|---|---|---|
| Schwung (stock Move + shim) | MoveOriginal with Schwung's shim | `/schwung-midi-inject`, the shim's ring into Move's MIDI input; writing it breaks the Move side's "only **read** Schwung's shared memory" rule. `move_midi_inject_to_move()` exists only in a tool's JavaScript while its UI is open. |
| a standalone such as Movy, booted directly | its own host binary | only what that program offers; no shim, no ring |
| stock Move, no Schwung | Move | none |

The picture works everywhere only because Schwung and Movy happen to publish
the screen to the same segment. There is no such common path for input, so
control would need one adapter per platform, each on undocumented
internals, or a shared input convention adopted by Schwung and Movy (a
change in Schwung, which this project must not require). Gestures that act
on the Tab5 alone work the same however the Move was booted.

## Install

1. Build: `scripts/build.sh` (ESP-IDF in a container, podman or docker).
   Output: `dist/move-display-tab5.bin`, an app image.
   - The container is `espressif/idf:v5.4.1` with component manager 2.5.2
     (`scripts/Containerfile`). The image's own 2.1.2 fails: its solver
     reads the manifests of every esp_hosted release, and newer ones use a
     syntax it cannot parse, even though 1.4.0 is pinned.
   - `dependencies.lock` is committed. Its component hashes are the same as
     in M5Stack's user demo lock, i.e. the same code that runs against the
     stock C6 slave.
2. Copy it to the SD card, install it with Launcher, put
   `move-display.cfg` in the card's root.
3. Boot once, then add `move-display.key.pub` (now on the card) to the Move
   with the Move Display tool ([SSH_START.md](SSH_START.md), section 2).
4. For development without Launcher, `idf.py flash` writes our own
   bootloader and partition table. **That replaces Launcher**; use it only on
   a Tab5 that does not need it.

## To check on the hardware

- Which panel variant the Tab5 has, and that both init paths work.
- Rotation 0 vs 180 relative to the USB port; the colour order if a
  non-grey `fg`/`bg` comes out wrong.
- That the stock C6 slave and esp_hosted 1.4.0 connect as in M5's demo, and
  that Wi-Fi works with no NVS (`WIFI_STORAGE_RAM`, no `nvs_flash_init`).
- That Launcher accepts and boots the image.
- Latency end to end.
- ssh start: handshake time on the P4, against the Move's OpenSSH 8.9;
  that the Move's sshd accepts the key from `ableton`'s `authorized_keys`
  with `StrictModes`; that FAT writes of the key files work on the cards in
  use.
