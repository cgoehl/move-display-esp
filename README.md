# move-display-tab5

Shows the Ableton Move's screen on an M5Stack Tab5, full screen, over Wi-Fi.

The `move-display-d` daemon on the Move streams the screen; this firmware
draws it. The daemon comes with the Move Display Schwung tool from
[move-display-module](https://github.com/cgoehl/move-display-module), which also holds the wire protocol
([docs/PROTOCOL.md](https://github.com/cgoehl/move-display-module/blob/main/docs/PROTOCOL.md)) and the design
rationale ([docs/ARCHITECTURE.md](https://github.com/cgoehl/move-display-module/blob/main/docs/ARCHITECTURE.md)).

See [docs/CONCEPT.md](docs/CONCEPT.md) for the design.

## Install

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

- **Swipe up / down** anywhere: brightness, in even steps as seen, from
  very dark (the pixels dim with the backlight) to full. **Double tap**:
  backlight off and on. Until reset; `brightness` in `move-display.cfg` is
  the start value.
- When there is no picture, the screen says what is missing, layer by
  layer: Wi-Fi, name resolution (`move.local`), UDP 7690, the ssh start.

## Build

```sh
scripts/build.sh           # ESP-IDF v5.4.1 in a container (podman or docker)
make -C core test          # the hardware-free logic, on the PC
make -C core interop       # against the real daemon (needs ../move-display-module)
make -C core ssh-interop   # the ssh start against a local sshd and the daemon
```

`scripts/build.sh` writes `dist/move-display-tab5.bin`. With a local ESP-IDF
v5.4.1, `idf.py build` works too. `idf.py flash` replaces Launcher (it writes
our own bootloader and partition table); use it only on a Tab5 that does not
need Launcher.

## Status

Runs on a Tab5 (ILI9881C variant) with a Move, including the ssh start.
Touch adjusts the backlight only; it does not control the Move (see the
concept for why). The ST7123 variant's panel and touch paths are untested.
