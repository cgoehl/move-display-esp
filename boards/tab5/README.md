# Board: M5Stack Tab5

ESP32-P4 with a 5" 1280×720 MIPI-DSI panel, capacitive touch, microSD, and
Wi-Fi through an ESP32-C6 co-processor. `boards/tab5/board/` implements
`hal.h` (`hal_tab5.c` on top of the bring-up in `board.c`); the app is the
same as for every board ([docs/CONCEPT.md](../../docs/CONCEPT.md)).

## Constraints

1. **Coexist with M5 Launcher and other firmware.** The Tab5 is shared with
   other apps through [Launcher](https://github.com/bmorcelli/Launcher). We
   ship a plain ESP-IDF **app image** that Launcher installs from the SD card
   into one of its app partitions (`partitions.csv` here is only for
   `idf.py flash`, which replaces Launcher).
2. **The Wi-Fi co-processor is not reflashed.** The Tab5's ESP32-C6 runs
   M5Stack's stock esp-hosted slave (`ESP32C6-WiFi-SDIO-Interface-V1.4.1`).
   The host side pins the component versions that M5Stack's own user demo
   ships with that slave: `espressif/esp_hosted` **1.4.0** and
   `espressif/esp_wifi_remote` **0.8.5**, on ESP-IDF **v5.4.1**
   (`board/idf_component.yml`, `dependencies.lock`: the same component
   hashes as M5Stack's demo lock). Changing any of these is a compatibility
   decision, not a routine update.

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

## Touch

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
  the BSP sets them); `md_render_view_from_panel` turns them into the landscape
  view for `rotation` 0 or 180, the inverse of `md_render`'s mapping, so
  "up" is up as you look at it; `hal_touch_read` scales that to -1..1.


## Light

The backlight (GPIO 22, LEDC, 12 bit) is set in 0.01 % steps down to 0.5 %;
below that it stays there and the picture's colours dim instead, to 25 % of
`fg`/`bg` at level 1 (`md_light_split(light, 50, …)` in `hal_tab5.c`).

## Boot details

- The first I2C write used to be the IO expanders' software reset; the
  expander NACKs it while it resets, and after that NACK ESP-IDF 5.4.1 may
  wait for "bus idle" forever (a black screen). The reset is gone; every
  register is written instead, and the bus is freed (9 clocks and a STOP)
  before the driver takes it.
- LCD and touch get a reset pulse through IO expander 1 (P4, P5).
- Started from Launcher, only the P4 is reset; everything on the I2C bus
  keeps the state Launcher left it in.

## Install and build

1. Build: `scripts/build.sh tab5` (ESP-IDF in a container, podman or docker).
   Output: `dist/move-display-tab5.bin`, an app image.
   - The container is `espressif/idf:v5.4.1` with component manager 2.5.2
     (`scripts/Containerfile`). The image's own 2.1.2 fails: its solver
     reads the manifests of every esp_hosted release, and newer ones use a
     syntax it cannot parse, even though 1.4.0 is pinned.
   - `boards/tab5/dependencies.lock` is committed. Its component hashes are the same as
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
