# WiFi Combo Select — Flipper Zero companion app

A small `.fap` app that gives you a proper on-device menu for picking which
firmware the WiFi Dev Board boots into, instead of typing into the UART
Terminal app.

## Install (prebuilt)

Copy `combo_select.fap` to `SD Card/apps/GPIO/` on your Flipper Zero (via
qFlipper's file browser, or drag-and-drop if the SD card is mounted as USB
storage). It'll show up under **Apps → GPIO → WiFi Combo Select**.

## Build from source

Requires [ufbt](https://github.com/flipperdevices/flipperzero-ufbt)
(`pip install ufbt`, then `ufbt update`):

```
cd flipper-app
ufbt
```

Output: `dist/combo_select.fap`.

## What it does

1. Open the app, pick a firmware from the menu.
2. It opens UART0 (GPIO43 TX / GPIO44 RX, 115200 8N1 — the same pins the
   dev board plugs into) and sends `+++MENU+++`, which makes whichever
   firmware is currently running jump back to the dev board's selector menu.
3. After a short delay for the board to reboot into the selector, it sends
   the matching key (`1`, `2`, or `3`) to boot the firmware you picked.
4. Any text the board sends back is shown live on screen; press Back to
   return to the menu.

This only talks to the WiFi Dev Board over its existing UART connection —
it does not read, write, or modify your Flipper Zero's own firmware.

## License

MIT — see the repo's top-level [LICENSE](../LICENSE).
