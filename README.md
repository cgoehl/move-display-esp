# move-display-tab5

Shows the Ableton Move's screen on an M5Stack Tab5, full screen, over Wi-Fi.

It is a receiver for [move-display](https://github.com/cgoehl/move-display):
the `move-display-d` daemon on the Move (installed with the move-display
Schwung tool) streams the screen; this firmware draws it. It can run next to
the ESP32-C3/C6 OLED receiver.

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
4. Start the app. On the Move, open the move-display tool and start it.

The firmware writes nothing to the flash or the SD card and does not touch
the Wi-Fi co-processor's firmware, so Launcher and other apps keep working.

## Build

```sh
scripts/build.sh           # ESP-IDF v5.4.1 in a container (podman or docker)
make -C core test          # the hardware-free logic, on the PC
make -C core interop       # against the real daemon (needs ../move-display)
```

`scripts/build.sh` writes `dist/move-display-tab5.bin`. With a local ESP-IDF
v5.4.1, `idf.py build` works too. `idf.py flash` replaces Launcher (it writes
our own bootloader and partition table); use it only on a Tab5 that does not
need Launcher.

## Status

Built and tested on the PC; not yet run on a Tab5. Touch input is not in v1
(see the concept for why).
