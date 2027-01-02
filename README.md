# xtreme house 16 Channel I/O

**English** · [Deutsch](README.de.md)

[![Release](https://img.shields.io/github/v/release/dr-apple/xtreme-house-16-channel-io)](https://github.com/dr-apple/xtreme-house-16-channel-io/releases)
[![Platform](https://img.shields.io/badge/platform-ESP8266-informational.svg)](https://www.wemos.cc/en/latest/d1/d1_mini.html)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](https://www.home-assistant.io/integrations/mqtt/)

![xtreme house](brand/logo.png)

Custom firmware for a 16-channel input module (MCP23017 over I2C, Wemos D1 mini / ESP8266).
The 16 inputs are switches, push buttons or shutter buttons. The module reports every gesture (single, double, triple, long, combo) to Home Assistant. Configuration, Wi-Fi, MQTT and updates run in the web interface, no ESPHome needed.

## Install in the browser

**[Open the web installer](https://dr-apple.github.io/xtreme-house-16-channel-io/)** – works in Chrome or Edge on a computer. Connect the board with a USB data cable, start the installation and choose the serial port. Your saved settings are kept.

## Features

- 16 inputs: switches, push buttons or shutters (open/close inputs with run time)
- Device types: light, dimmed light, fan heater, electric heating, fan, socket, pump, valve, shutter, garage door, projector screen, siren, speaker, subwoofer, buzzer, door opener, free
- Sensors (from 0.1.43): door, window, gate, mailbox and motion sensor, in Home Assistant as real sensors with open/closed or motion
- Gestures per input: single, double, triple, long and combo (two buttons at once)
- MQTT discovery for Home Assistant, the room is passed as area. Room names can have 24 characters (from 0.1.44, 16 before)
- Web interface in German and English, light and dark theme
- Export and import of the configuration, credentials optionally encrypted
- Update check against the GitHub releases or upload of a firmware file
- Reboot button in Home Assistant and in the web interface

## Web interface

The inputs with device type, channel and button type:

![Inputs](docs/images/web-eingaenge.jpg)

Device status (version, Wi-Fi, IP, signal, MQTT, uptime):

![Status](docs/images/web-status.jpg)

Settings with configuration, network, security, backup, firmware and system:

![Settings](docs/images/web-einstellungen.jpg)

*Configuration*: hold time for the long press and the type of each channel (off, switch, shutter, button). A shutter can use two buttons or one:

![Configuration](docs/images/web-konfiguration.jpg)

### Door contacts and motion sensors

From 0.1.43: choose *Door*, *Window*, *Gate*, *Mailbox* or *Motion sensor* as device type. The channel is then a sensor and sends no gestures:

![Sensors](docs/images/web-melder.jpg)

| Device type | Device class in HA | `ON` means |
|---|---|---|
| Door, gate | `door` | open |
| Window | `window` | open |
| Mailbox | `opening` | open |
| Motion sensor | `motion` | motion |

Normally the contact is closed while the door is shut, and a motion sensor closes it on motion. If yours works the other way round, switch it in the channel settings. After a restart the module only reports once it has read the contact reliably, so a shut door does not briefly show as open.

## First start

1. Power the device. Without Wi-Fi it opens the open setup network `xh16io-Setup` (no password) after 30 s. It switches off as soon as a Wi-Fi network is connected.
2. Open `http://xh16io.local` (with your own device name `http://<device-name>.local`, e.g. `basement-panel.local`; up to 0.1.36 `http://xh16io-<name>.local`) or the IP address from your router, and enter Wi-Fi and MQTT under *Settings → Network*. *Search Wi-Fi* lists the networks nearby, tap one to take over its name (from 0.1.35).

**Several modules:** the MQTT ID is built from the device name, so every module needs its own name. Up to 0.1.37 only the first 16 characters counted, so “16 Kanal Eingang Modul 2” and “… Modul 3” got the same ID. From 0.1.38 the whole name counts. Existing devices keep their ID after the update until you rename them. Renaming creates a new device in Home Assistant.

**Input chip address:** at startup the module looks for the MCP23017 on the addresses `0x20` to `0x27` and uses the first one that answers (from 0.1.42, before that only `0x20`). `GET /api/state` shows the address under `sys.i2c` as a decimal number, `0` means none was found and no button press will arrive.

**Reset Wi-Fi:** switch the power off and on five times in a row (less than 10 s each). Only the Wi-Fi credentials are deleted, the setup network opens immediately (from 0.1.35).

**Update check before 0.1.35:** GitHub changed its certificate on 26 December 2026. Older versions report `http -1` since then. Upload the new firmware file once under *Settings → Firmware*, or install the update in Home Assistant.

**Wi-Fi not found again:** if the module has not found its way back to the Wi-Fi for 10 minutes, it restarts by itself. It waits while someone is connected to the setup network (from 0.1.36).

**Restart during the update check before 0.1.36:** several simultaneous requests to the web interface during the check could restart the module. Fixed from 0.1.36.

## Gestures

| Gesture | What the module reports |
|---|---|
| single | One short press |
| double | Two short presses in quick succession |
| triple | Three short presses in quick succession |
| long | Button held longer than the hold time (default 800 ms, adjustable from 100 to 5000 ms). Reported when the hold time is over, or only on release |
| combo | Two buttons pressed within 300 ms. The single and long actions of these two buttons are skipped |

Each input also has a sensor that is `on` while the button is pressed. Use it to dim or to move a shutter for as long as the button is held.

On buttons with several gestures, *single* is reported only after a pause of 400 ms, because a second press could follow. Simple buttons report right on release.

This is how an input looks in Home Assistant:

![Input in Home Assistant](docs/images/ha-eingang.png)

### Buttons in Home Assistant

From 0.1.39 buttons are recognisable as buttons in Home Assistant: the gestures have the device class `button`, and the model is “Taster (Licht)” (button, light) or “Taster (Rollladen)” (button, shutter).

Buttons whose names differ only at the end by number, position or direction share one device. Room and device type must be the same:

| Channels in the same room | Device in Home Assistant |
|---|---|
| Light 1, Light 2, Light 3, Light 4 | **Light** with four buttons |
| Light left, Light right | **Light** with two buttons |
| Shutter open, Shutter close | **Shutter** with two buttons |
| Light floor lamp | **Light floor lamp**, stays on its own |

Grouping applies to numbers and to left, right, top, bottom, open, close, up, down and stop (and the German words). It covers the kind *Button* (*Single* and *Multi*), not the kind *Shutter*. Entity IDs and MQTT topics stay the same. Tested with Home Assistant 2026.12. Older versions move the entities only after a restart, or right away with the *xtreme house* integration from 0.1.62.

## MQTT

| Topic | Content |
|---|---|
| `xh16io/<channel>/state` | `ON`/`OFF` of the input (`<channel>` is the channel, e.g. `ch01`) |
| `xh16io/<channel>/event/<gesture>` | One gesture of a channel: `single`, `double`, `triple` or `long` |
| `xh16io/event` | All gestures as JSON, e.g. `{"ch":3,"event_type":"single"}` or `{"ch":3,"ch2":4,"event_type":"kombi"}` |
| `xh16io/availability` | `online` or `offline`, Home Assistant shows the module as unavailable when it fails (from 0.1.31) |
| `xh16io/fw/state` | Firmware information for Home Assistant |
| `xh16io/reboot/set` | Command `PRESS` reboots the module |

With your own device name, every topic starts with `xh16io-<name>` instead of `xh16io`.

## Home Assistant integration

The module is found through MQTT discovery. You link its channels in Home Assistant with the **xtreme house** integration:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, custom repository).

## HTTP API

| Endpoint | Method | Purpose |
|---|---|---|
| `/api/state` | GET | Device state and inputs |
| `/api/input?ch=1&v=1` | POST | Simulate an input for testing: `v=1` pressed, `v=0` released, `v=x` ends the simulation. Channels count from **1** |
| `/api/input?ch=1&v=0&n=3&on=80&off=80` | POST | Simulate a click sequence: `v` start delay in ms, `n` count (1–10), `on`/`off` pressed/released time in ms |
| `/api/config` | GET / POST | Read and save the configuration |
| `/api/network` | POST | Save Wi-Fi and MQTT |
| `/api/update` | POST | Upload a firmware file (`firmware=@…`) |
| `/api/update/check`, `/api/update/info` | POST / GET | Update check |
| `/api/reboot` | POST | Reboot |
| `/api/password` | POST | Web interface password |
| `/api/export`, `/api/import` | POST | Back up and restore the configuration |

## Development

- PlatformIO, board `d1_mini`: `pio run -e d1_mini`
- Optional `src/secrets.h` with `WIFI1_SSID`, `WIFI1_PASS`, `WIFI2_SSID`, `WIFI2_PASS`, `MQTT_HOST`, `MQTT_USER`, `MQTT_PASS` as start values. The file stays local (see `.gitignore`).
- The web installer serves `docs/firmware/xh16io.bin` through GitHub Pages. Copy the new build there with every release.

## License

Free for private use, commercial use only with permission. See [LICENSE](LICENSE). The logo is excluded.
