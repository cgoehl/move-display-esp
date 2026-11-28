# Concept: move-display-esp

ESP-IDF firmware that shows the Ableton Move's screen on an ESP32 board
with a screen: a receiver for the `move-display-d` daemon from
[move-display-module](https://github.com/cgoehl/move-display-module). The
board-specific parts are behind `hal.h`; the first board is the M5Stack
Tab5 ([boards/tab5/README.md](../boards/tab5/README.md)).

The wire protocol is defined in move-display-module's
[`docs/PROTOCOL.md`](https://github.com/cgoehl/move-display-module/blob/main/docs/PROTOCOL.md) (v1); why it is
Wi-Fi, UDP and whole frames is its
[`docs/ARCHITECTURE.md`](https://github.com/cgoehl/move-display-module/blob/main/docs/ARCHITECTURE.md). This repo
implements the client rules and the ssh start; Move-side changes go to
move-display-module. The daemon serves up to 4 clients, so several
receivers can mirror at the same time.

## Constraints

1. **Never write the flash.** Boards are often shared with other firmware
   (the Tab5 through Launcher), so the firmware is a plain app image:
   - no partition of its own (no NVS namespace, no SPIFFS, no data
     partition); settings live on the board's storage (an SD card);
   - no NVS writes (Wi-Fi config storage is `WIFI_STORAGE_RAM`,
     `nvs_flash_init` is never called), no `otadata`, no `esp_ota_*` calls,
     no coredump to flash;
   - storage is left as it was, except for the firmware's own files: on
     first boot it creates `move-display.key`, `move-display.key.pub` and
     `move-display.ap` (the own AP's password), and after the first login
     `move-display.known_host` (create-only, each once; see
     [SSH_START.md](SSH_START.md)).
2. **Board constraints are the board's.** The Tab5's (Launcher, the stock
   Wi-Fi co-processor firmware and the pinned components that go with it)
   are in [boards/tab5/README.md](../boards/tab5/README.md).

## Firmware

**C on ESP-IDF v5.4.1.** ESP-IDF has drivers for what the boards need
(MIPI-DSI and the esp-hosted SDIO link on the Tab5), and vendor code (BSPs,
panel init sequences) is C. The protocol header is the daemon's
`protocol.h`, copied unchanged.

Layout:

- `core/`: everything without hardware, plain C11, tested on the PC
  (`make -C core test`), and an IDF component:
  - `protocol.h`: copied from move-display-module `daemon/protocol.h`
  - `md_receiver`: the client rules (HELLO pacing, session/seq acceptance,
    refresh skipping, no-signal timeout), testable without a clock
  - `md_cfg`: the config-file parser
  - `md_text`: status screens, drawn into a 128×64 frame
  - `md_gesture`, `md_light`: touch gestures, brightness as seen
  - `md_ssh`, `md_sshstart`: ssh formats, when to start the daemon
  - `md_render`: 128×64 → a rotated, scaled RGB565 portrait panel (the
    Tab5's; there for its PC tests)
- `main/`: the app, the same for every board: Wi-Fi, the mirror task,
  status screens and light (`display.c`), the touch task, the ssh task
  (`ssh_start.c`) and `md_ssh_client.c` (libssh2 and mbedTLS only, also
  built on the PC: `make -C core ssh-interop`)
- `components/md_hal/hal.h`: the board interface
- `components/libssh2/`: libssh2 1.11.1 with its mbedTLS backend, vendored
  (BSD-3-Clause)
- `boards/<board>/`: one board: its `board` component (implements `hal.h`),
  `sdkconfig.defaults`, `partitions.csv`, `dependencies.lock`

## Boards and the HAL

`hal.h` is what a board provides; `main/` uses nothing else of the
hardware.

| | call | the board does |
|---|---|---|
| start | `hal_init`, `hal_board_name` | power, buses, expanders; its name in `boards/` (logs, HELLO name and ssh key comment `move-display-<name>`) |
| display | `hal_display_init(rotation)`, `hal_display_set_rotation` | panel and backlight up |
| | `hal_display_show(frame, fg, bg)` | draws the Move's raw 128×64 pixels (PROTOCOL.md page layout) in two colours, scaled to its panel as it sees fit |
| | `hal_display_set_light(light)` | light 0..1 of full (already "as seen"); splits it between backlight and pixel dimming; returns 1 if the pixels changed, and the app shows the last frame again |
| touch | `hal_touch_init`, `hal_touch_read(&x, &y)` | the first touch point in the picture as seen, x -1 left .. 1 right, y -1 bottom .. 1 top |
| storage | `hal_storage_read`, `hal_storage_write_new` | the settings and ssh files; never replaces a file |

Threads: frames from the mirror task, the light from any task (serialised
in `main/display.c`), touch from the touch task.

Build: `scripts/build.sh <board>` sets `BOARD`, which picks
`boards/<board>/board` as the component `board`, adds
`boards/<board>/sdkconfig.defaults` to the common one, uses
`boards/<board>/dependencies.lock`, and builds in `build/<board>`. The image
is `move-display-<board>.bin`. ESP-IDF builds one chip per build, so a
board is also a chip choice.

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
ap_after = 20           # no network this long: own AP move-disp; 0 = never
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
  `move-display-<board>`, frames drawn as soon as they arrive (newest wins).
- When HELLOs get no answer for 3 s, the daemon is started over ssh with a
  key that can only do that, then retried after 10 s, 30 s and every 60 s.
  See [SSH_START.md](SSH_START.md).

## Away from home: the receiver's own access point

No home network on the road: the receiver can be the access point, and the
Move joins it as a normal Wi-Fi client. Everything else stays the same
(UDP 7690, mDNS `move.local`, the ssh start and its keys). The AP runs a
DHCP server (192.168.4.x); if `move.local` does not answer within three
tries, the device that took an address from us is taken to be the Move.

| mode | what | how it starts |
|---|---|---|
| client | the configured network (`ssid`, `pass`) | at boot; menu |
| AP: same as home | an AP with the configured `ssid` and `pass`: a Move that knows the home network joins by itself, nothing to set up | menu only, until reset. **Never at home**: phones and the Move would roam to a network without internet |
| AP: move-disp | an AP `move-disp` with the password from `move-display.ap` | menu; and by itself when the configured network is not there for `ap_after` seconds (default 20, 0 = never) |

- `move-display.ap` is made on first boot like the ssh key: 16 random
  lowercase letters (about 75 bits, hardware RNG, unbiased; no digits, which
  are clumsy to type on the Move), one line, create-only. Delete it for a
  new one. That format is only how a new one is made: any WPA2 passphrase
  (8 to 63 printable characters) on the file's first line is used as it
  is, so you can put your own there. The menu shows it; enter it on the
  Move once (Settings → Wi-Fi → `move-disp`), the Move remembers it. A
  phone on `move-disp` reaches Schwung Manager too.
- The fallback runs as AP and client at once and keeps trying the
  configured network; when that is back (the router was only rebooting),
  the AP goes away and it is a plain client again. A mode picked in the
  menu stays until another is picked or the board resets; nothing is
  written (the firmware never rewrites a file).
- WPA2-PSK, channel 6, up to 4 devices. The AP's mode, address and the
  menu are in `main/wlan.c` and `main/menu.c`; boards need nothing for it
  (on the Tab5 the C6 does the AP, through esp_hosted).

The menu (double tap on the left half; tap a line; closes by itself after
30 s), the current mode marked `*`:

```
      Wi-Fi mode
   *client: uurt
  AP: same as home!
    AP: move-disp
 pw: kqxbqzmeaozdwhel
```

## Power

The backlight dims to `dim_brightness` after `dim_after` seconds without a
signal and comes back with the first frame. No sleep modes in v1.

## Touch: the backlight only

On boards with touch (`hal_touch_read`, normalised to -1..1 in the picture
as seen; `core/md_gesture` does the rest, tested on the PC):

| gesture | does |
|---|---|
| swipe up / down, **right half** | brightness follows the finger: three quarters of the screen height is the whole range, level 1–100 |
| double tap, right half | backlight off, or back on |
| double tap, **left half** | the Wi-Fi menu, open or closed ("Away from home") |
| tap a line (menu open) | choose that Wi-Fi mode |
| any touch | wakes a dimmed backlight for `dim_after` seconds |

Levels are brightness as seen: the eye sees ratios, so the light is
exponential in the level, the same factor (about 7 %) per step, from
0.125 % of full at 1 to full at 100 (`core/md_light`):

| level | 1 | 10 | 30 | 50 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|
| light, % of full | 0.13 | 0.23 | 0.9 | 3.4 | 13 | 26 | 51 | 100 |

How a board reaches that light is its own business (`hal_display_set_light`):
a backlight at a few percent is still bright, and much lower an LED is not
reliable, so a board sets its backlight down to the lowest steady level and
dims the picture's colours below that (`md_light_split` helps; the Tab5's
floor is 0.5 %). `brightness` and `dim_brightness` use the same levels.

The level lasts until reset; `brightness` in `move-display.cfg` stays the
start value (the firmware never rewrites the settings file).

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
on the receiver alone work the same however the Move was booted.

