# Flipper Zero WiFi Dev Board — Combo Firmware

**[🌐 Flash it in your browser](https://nolancrowley101-bot.github.io/flipper-wifi-combo-firmware/)** — no software install, just Chrome or Edge.

One flashable image for the official **Flipper Zero WiFi Dev Board** (ESP32-S2-WROVER, 4MB flash) that lets you switch between three community firmwares at runtime, without reflashing:

- **[ESP32 Marauder](https://github.com/justcallmekoko/ESP32Marauder)** v1.21.1
- **[FlipperHTTP](https://github.com/jblanked/FlipperHTTP)**
- **[wol-flipper](https://github.com/keetsta/wol-flipper)** (Wake-on-LAN)

Your Flipper Zero's own firmware is completely untouched by any of this — it only replaces what's flashed on the WiFi Dev Board module.

`ssh-runner` was left out because it targets ESP32-S3 hardware, which the official dev board's ESP32-S2 chip can't run. FlipTelegram was swapped for FlipperHTTP, the generic companion firmware FlipTelegram and similar `.fap` apps actually depend on.

## How it works

There's no physical button or screen on the dev board, so this uses a custom **6-slot OTA partition table** plus a tiny selector app in the factory partition:

```
nvs        0x9000    20 KB   NVS storage
otadata    0xe000     8 KB   OTA slot tracker
factory    0x10000   320 KB  selector menu app
ota_0      0x60000  1344 KB  ESP32 Marauder
ota_1      0x1B0000 1344 KB  FlipperHTTP
ota_2      0x300000  704 KB  wol-flipper
spiffs     0x3B0000  320 KB  shared settings storage
```

On boot, the selector prints a menu over the same UART link the Flipper's **UART Terminal** app already uses:

1. Power on / reset the board — a menu lists the three firmwares.
2. Type `1`, `2`, or `3` and press enter, or wait ~8 seconds to boot whatever you picked last time.
3. That firmware then runs exactly as it would standalone.
4. At any time, type `+++MENU+++` over serial to jump straight back to the selector — `esp_ota_set_boot_partition()` + `esp_restart()`, no re-flashing.

Each upstream firmware is built from its **unmodified official source**, with one `#include` and a small sentinel check added to its serial command parser — see [`patches/`](patches/) for the exact diffs. Marauder and FlipperHTTP share one SPIFFS partition safely (different settings filenames, no collision).

### WiFi Combo Select — companion Flipper app

Typing into a terminal app works, but [`flipper-app/combo_select.fap`](flipper-app/) gives you a real on-device menu instead. Build it with [ufbt](https://github.com/flipperdevices/flipperzero-ufbt) (`ufbt` from inside `flipper-app/`) or grab the prebuilt `flipper-app/combo_select.fap`, then copy it to `SD Card/apps/GPIO/` on your Flipper (or sideload with qFlipper). Pick a firmware from its menu and it sends `+++MENU+++`, waits for the board to reboot into its selector, then sends the matching key (`1`/`2`/`3`) for you — same UART pins and protocol as above. It's a plain `.fap` app installed alongside your existing Flipper firmware; it doesn't touch the firmware itself.

## Flashing

### Option A — web flasher (easiest)

Open **[the GitHub Pages site](https://nolancrowley101-bot.github.io/flipper-wifi-combo-firmware/)** in Chrome or Edge, plug in the dev board over USB, click **Connect & Flash**. Uses [ESP Web Tools](https://esphome.github.io/esp-web-tools/) (Web Serial API) — nothing to install.

### Option B — esptool, single merged file

```
esptool.py --chip esp32s2 write_flash 0x0 firmware/combo_merged_4MB.bin
```

### Option C — esptool, individual files

```
esptool.py --chip esp32s2 write_flash \
  0x1000   firmware/combo_bootloader.bin \
  0x8000   firmware/combo_partitions.bin \
  0x10000  firmware/selector_factory.bin \
  0x60000  firmware/marauder_ota0.bin \
  0x1B0000 firmware/flipperhttp_ota1.bin \
  0x300000 firmware/wol_ota2.bin
```

Or use the Flipper's own **ESP Flasher** app, which supports flashing several files at custom offsets. Full offset/size table in [`FLASH_MAP.txt`](FLASH_MAP.txt).

After flashing, the board boots straight into the selector (a fresh flash leaves `otadata` blank, so the ROM bootloader defaults to the factory partition).

## Repo layout

```
index.html, manifest.json   — the web flasher (GitHub Pages root)
firmware/                   — prebuilt, size-verified binaries for all three firmwares + selector
flipper-app/                — WiFi Combo Select, the companion Flipper Zero app (.fap) + source
patches/                    — the few lines added to each upstream source, as unified diffs
combo/                      — ComboSelector.h / .cpp, the shared "return to menu" glue code
selector/                   — selector.ino, the factory-partition menu app source
partitions/                 — the combo partition table (CSV)
FLASH_MAP.txt               — offset/size reference
```

## Building from source

Each firmware is built from its own upstream repo with the patch in `patches/` applied, against the partition table in `partitions/combo_partitions.csv`:

1. Clone the upstream repo (Marauder, FlipperHTTP, or wol-flipper — links above).
2. `git apply patches/<name>.patch`
3. Copy the matching `ComboSelector.h`/`.cpp` from `combo/` into the project (same folder as its main source file).
4. Build with that project's normal toolchain (Arduino-CLI for Marauder/FlipperHTTP, PlatformIO for wol-flipper), using `partitions/combo_partitions.csv` as the partition table.
5. The selector app (`selector/selector.ino`) builds standalone with Arduino-CLI against the same partition table, targeting the `factory` slot.
6. The companion Flipper app builds standalone: `cd flipper-app && ufbt` (needs [ufbt](https://github.com/flipperdevices/flipperzero-ufbt)); outputs `dist/combo_select.fap`.

## Caveats

- Built and size-verified by compiling each firmware and app from source; not flashed or tested on physical hardware as part of this repo.
- Third-party firmware is unmodified upstream logic — only the menu-return sentinel was added. Bugs in Marauder, FlipperHTTP, or wol-flipper themselves are upstream issues.

## License

This repo's own code (selector app, `ComboSelector` glue, the WiFi Combo Select Flipper app, web flasher) is MIT-licensed — see [`LICENSE`](LICENSE).

The bundled binaries are compiled from unmodified upstream sources, all MIT-licensed:
[ESP32Marauder](https://github.com/justcallmekoko/ESP32Marauder) (© Justin Kramer / Just Call Me Koko),
[FlipperHTTP](https://github.com/jblanked/FlipperHTTP) (© JBlanked),
[wol-flipper](https://github.com/keetsta/wol-flipper) (© keetsta).
Full credit to their respective authors.
