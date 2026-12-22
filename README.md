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
- Device types: light (dimming), fan, siren, buzzer, door opener, screen, socket, pump, valve, speaker, subwoofer
- Gestures per input: single, double, triple, long (start and end are reported) and combo (two buttons at once)
- MQTT discovery for Home Assistant, the room is passed as area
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

## First start

1. Power the device. Without Wi-Fi it opens the open setup network `xh16io-Setup` (no password) after 30 s. It switches off as soon as a Wi-Fi network is connected.
2. Open `http://xh16io.local` or the IP address from your router, and enter Wi-Fi and MQTT on the network page.

## Gestures

| Gesture | What the module reports |
|---|---|
| single | One short press |
| double | Two short presses in quick succession |
| triple | Three short presses in quick succession |
| long | One press held longer. Also a sensor that is `on` while held |
| combo | Two buttons pressed within 300 ms. The single and long actions of these two buttons are skipped |

All gestures go to the shared topic `<module>/event` as JSON, for example `{"ch":3,"event_type":"single"}`. The [xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) uses this topic.

## MQTT

| Topic | Content |
|---|---|
| `xh16io/<channel>/state` | `ON`/`OFF` of the input (`<channel>` is the channel, e.g. `ch01`) |
| `xh16io/event` | Gestures as JSON (see above) |
| `xh16io/fw/state` | Firmware information for Home Assistant |
| `xh16io/reboot/set` | Command `PRESS` reboots the module |

## Home Assistant integration

The module is found through MQTT discovery. You link its channels in Home Assistant with the **xtreme house** integration:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, custom repository).

## HTTP API

| Endpoint | Method | Purpose |
|---|---|---|
| `/api/state` | GET | Device state and inputs |
| `/api/input?ch=` | GET | State of a single input |
| `/api/config` | GET / POST | Read and save the configuration |
| `/api/network` | GET / POST | Wi-Fi and MQTT |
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
