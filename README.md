# move-display-esp

Shows the Ableton Move's screen on an ESP32 board with a screen, over
Wi-Fi. ESP-IDF firmware; everything board-specific (panel, backlight,
touch, storage) is behind a small HAL, so a new board is one directory in
`boards/`.

| board | | image |
|---|---|---|
| [M5Stack Tab5](https://docs.m5stack.com/en/core/Tab5) (ESP32-P4, 5" 1280×720) | full screen, touch | `move-display-tab5.bin` |

The `move-display-d` daemon on the Move streams the screen; this firmware
draws it. The daemon comes with the Move Display Schwung tool from
[move-display-module](https://github.com/cgoehl/move-display-module), which also holds the wire protocol
([docs/PROTOCOL.md](https://github.com/cgoehl/move-display-module/blob/main/docs/PROTOCOL.md)) and the design
rationale ([docs/ARCHITECTURE.md](https://github.com/cgoehl/move-display-module/blob/main/docs/ARCHITECTURE.md)).

See [docs/CONCEPT.md](docs/CONCEPT.md) for the design.

## Install

The Tab5, as the board there is (other boards: their `boards/<board>/README.md`):

1. Get `move-display-tab5.bin` (from a release, or build it, below).
2. Copy it to the Tab5's SD card and install it with
   [Launcher](https://github.com/bmorcelli/Launcher).
3. Put a `move-display.cfg` in the card's root:

   ```ini
   ssid = "My Network"
   pass = "password"
   host = move.local
   ```

   All settings: [docs/CONCEPT.md](docs/CONCEPT.md#settings-move-displaycfg-on-the-sd-card),
   or [move-display.cfg.example](move-display.cfg.example).
4. On the Move, install the Move Display tool
   ([move-display-module](https://github.com/cgoehl/move-display-module#install)),
   if it is not there yet.
5. Start the app. On first boot it writes an ssh key pair to the card
   (`move-display.key`, `move-display.key.pub`).
6. Let the Tab5 start the mirror by itself: add `move-display.key.pub` (not
   `move-display.key`, the private key) to the Move, in one of two ways:

   - Copy it with Schwung Manager's file browser
     (`http://move.local:7700/files`) into
     `/data/UserData/move-display/keys/`, then open Tools → Move Display on
     the Move and click to add the key.
   - With ssh access to the Move (Schwung's installation set that up): put
     the SD card into your PC and run

     ```sh
     curl -fsSL https://raw.githubusercontent.com/cgoehl/move-display-module/main/scripts/add-receiver-key.sh \
         | sh -s -- /path/to/card/move-display.key.pub
     ```

     (or `scripts/add-receiver-key.sh` from a clone of
     move-display-module).

   From then on, switching the Tab5 on starts the daemon over ssh, however
   the Move was booted (also straight into Movy). The key can do nothing
   else. Stop in the tool stays stopped until Start. Details:
   [docs/SSH_START.md](docs/SSH_START.md).

   Without the key: on the Move, Tools → Move Display, click the jog wheel
   to start.

The firmware writes nothing to the flash and does not touch the Wi-Fi
co-processor's firmware, so Launcher and other apps keep working. On the SD
card it creates only its own ssh files (the key pair, and
`move-display.known_host` with the Move's host key after the first login),
never replacing a file.

## Use

- **Swipe up / down** on the right half: brightness, in even steps as
  seen, from very dark (the pixels dim with the backlight) to full.
  **Double tap** on the right half: backlight off and on. Until reset;
  `brightness` in `move-display.cfg` is the start value.
- **Double tap on the left half**: the Wi-Fi menu. On the road, the Tab5
  can be the access point: `AP: move-disp` (password from
  `move-display.ap` on the card, shown in the menu; enter it once on the
  Move), or `AP: same as home!` (your home network's name and password, so
  the Move joins by itself; never use it at home). Without the home
  network for 20 s it starts `move-disp` by itself, and stops it once the
  home network is back. Details: [docs/CONCEPT.md](docs/CONCEPT.md#away-from-home-the-receivers-own-access-point).
- When there is no picture, the screen says what is missing, layer by
  layer: Wi-Fi, name resolution (`move.local`), UDP 7690, the ssh start.

## Build

```sh
scripts/build.sh tab5      # ESP-IDF v5.4.1 in a container (podman or docker)
make -C core test          # the hardware-free logic, on the PC
make -C core interop       # against the real daemon (needs ../move-display-module)
make -C core ssh-interop   # the ssh start against a local sshd and the daemon
```

`scripts/build.sh BOARD` builds in `build/BOARD` with that board's
sdkconfig and lock file and writes `dist/move-display-BOARD.bin`. Extra
arguments go to `idf.py` (`scripts/build.sh tab5 menuconfig`).

`idf.py flash` replaces Launcher (it writes our own bootloader and
partition table). To update an app Launcher installed, write only its
partition: find it in the partition table (`esptool read-flash 0x8000
0xc00 pt.bin`; Launcher names it after the app), check the image fits,
and `esptool write-flash <offset> dist/move-display-tab5.bin`.

### Layout and a new board

```
core/                hardware-free, plain C, tested on the PC (also an IDF component)
components/md_hal/   hal.h: the board interface
components/libssh2/  vendored libssh2 1.11.1
main/                the app, the same for every board
boards/<board>/
  board/             component "board": implements hal.h
  sdkconfig.defaults the chip, memory, Wi-Fi settings
  partitions.csv     for idf.py flash (Launcher uses its own)
  dependencies.lock  that board's pinned components
```

A new board: copy `boards/tab5`, implement `hal.h` (display: draw a 128×64
frame in two colours, set the light 0..1; touch: -1..1 in each direction;
storage: read, create-only write), set its chip in `sdkconfig.defaults`,
then `scripts/build.sh <board>`. CI builds every directory in `boards/`.
See [docs/CONCEPT.md](docs/CONCEPT.md#boards-and-the-hal).

## Status

Tab5: runs (ILI9881C variant) with a Move, including the ssh start.
Touch adjusts the backlight only; it does not control the Move (see the
concept for why). The ST7123 variant's panel and touch paths are untested.
