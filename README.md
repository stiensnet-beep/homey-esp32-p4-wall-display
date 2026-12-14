# ESP32-P4 wall display for Homey

A 10.1" touchscreen on the wall as a dashboard for a Homey Pro, built with ESPHome and LVGL on a Guition JC8012P4A1C (ESP32-P4 + ESP32-C6, 1280 × 800).

**This is an example, shared as is.** It runs in my house and is built around my own devices, energy data and the Dutch language. Use it to learn from or as a starting point. I do not offer support, but issues with fixes are welcome.

Forum topic with photos: https://community.homey.app/t/163513

![Clock screen](https://jpdijkstra.nl/wp-content/uploads/2026/11/muur-klok-1024x640.webp)

## What you will probably find most useful

| Part | Folder | Useful for |
|---|---|---|
| Board package | `firmware/packages/hardware.yaml` | Anyone with this board in ESPHome: pins, ESP32-C6 (esp_hosted), MIPI-DSI display, backlight, touch |
| Touch driver (GSL3680) | `firmware/components/gsl3680/` | Fixed copy: reads all five touch points and feeds the watchdog during the long touch-controller firmware upload |
| Camera (OV02C10, MIPI-CSI) | `firmware/components/p4_csi_camera/` | Working exposure, gain and white balance, and the camera running next to the display and touch. See [CAMERA-CHANGES.md](CAMERA-CHANGES.md) |
| Homey bridge | `server/dienst.js` | Lists and switches Homey devices through the local Web API, "All off" with undo, spoken confirmation on a cast speaker |
| Screen code | `firmware/muur.yaml`, `firmware/muur.h` | Example of a swipeable LVGL UI with pages, tiles and a settings page. Built for my house, texts in Dutch |

## How it works

```
ESP32-P4 display  <-->  small Node.js service (Docker)  <-->  Homey Pro (local Web API)
                               ^
                               |
                 energy data (data.json) + Buienradar weather
```

The display never talks to Homey directly and never logs in anywhere. A small service on an always-on computer (a NAS in my case):

- `server/muur.js` turns the energy data and the weather into `muur.json` (about 2 kB) with ready-made texts. The display fetches it every 10 seconds.
- `server/dienst.js` runs `muur.js`, serves the Homey device list to the display, and carries out the buttons through the Homey Web API with its own API key. The key stays on the server.

## Hardware

| Part | Details |
|---|---|
| Board | Guition JC8012P4A1C (sticker JC8012P4A1C_I_W_Y) |
| Chip | ESP32-P4 rev v3.2, 16 MB flash, 32 MB PSRAM; Wi-Fi and Bluetooth through an ESP32-C6 |
| Screen | 10.1" IPS, 1280 × 800, capacitive touch (GSL3680) |
| Camera | OV02C10, 2 MP, MIPI-CSI |
| Power | 5 V over USB-C |

Before you start: back up the factory firmware, and update the ESP32-C6 firmware. Mine came with 2.3.2. `muur.yaml` has an update entity for it ("ESP32-C6 firmware", `update:` with the esp-hosted manifest); start it once and it updates the C6 through the P4 (to 3.1.0 in my case).

## Getting started

Tested with ESPHome 2026.11.1 and Node.js 22.

### Firmware

1. Copy `firmware/secrets.yaml.example` to `firmware/secrets.yaml` and fill it in (Wi-Fi, keys, the URLs of the service, your location).
2. Build and flash once over USB, after that over Wi-Fi:
   ```
   esphome run muur.yaml --device COM5
   esphome run muur.yaml --device <ip-address>
   ```
3. Do not reset the board within a minute after an OTA update. The bootloader then rolls back to the previous firmware.

### Service

1. Create a Homey API key with device read and control rights (and flow rights if you want the spoken confirmation).
2. Copy `server/dienst.voorbeeld.json` to `dienst.json` and fill in your Homey IP address, the device names for "Downstairs lights" and "All off", and your location.
3. Your energy data must be available as `data.json`. `server/data.voorbeeld.json` shows the fields `muur.js` reads. Mine comes from my own collector; you will need to make your own, for example from Homey Insights or a P1 meter.
4. Run it with Docker (`server/compose.yml`) or directly: `node dienst.js --config dienst.json`.
5. Keep port 8765 on your home network. Do not forward it in your router.

## Language

Comments, file names and screen texts are in Dutch. Most of the texts are made in `server/muur.js`, so changing the language there does not need new firmware. The button labels and page titles are in `firmware/muur.h`.

## Credits

- Camera component based on [sullb/esphome-p4-csi-camera](https://github.com/sullb/esphome-p4-csi-camera) (MIT).
- Touch driver based on [kvj/esphome](https://github.com/kvj/esphome) (see its LICENSE.md).
- Weather from [Buienradar](https://www.buienradar.nl/) (Netherlands and Belgium only).
- Icons: [Material Design Icons](https://pictogrammers.com/library/mdi/).

## License

MIT for my own code, see [LICENSE](LICENSE). The two components in `firmware/components/` keep their own licenses.
