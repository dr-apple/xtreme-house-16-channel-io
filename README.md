# xtreme house 16 Channel I/O

**English** · [Deutsch](README.de.md)

[![Release](https://img.shields.io/github/v/release/dr-apple/xtreme-house-16-channel-io)](https://github.com/dr-apple/xtreme-house-16-channel-io/releases)
[![Platform](https://img.shields.io/badge/platform-ESP8266-informational.svg)](https://www.wemos.cc/en/latest/d1/d1_mini.html)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](https://www.home-assistant.io/integrations/mqtt/)

![xtreme house](brand/logo.png)

Custom firmware for a 16-channel input module (MCP23017 over I2C, Wemos D1 mini / ESP8266).
Configuration, Wi-Fi, MQTT and updates run in the device's web interface, no ESPHome needed.

## Install in the browser

**[Open the web installer](https://dr-apple.github.io/xtreme-house-16-channel-io/)** – works in Chrome or Edge on a desktop computer. Connect the board with a USB data cable, click install and pick the serial port. Your saved settings are kept.

## Features

- 16 channels: switch, push button or shutter (open/close inputs, run time)
- Device types such as light, fan, siren, buzzer, door opener and projector screen
- MQTT discovery for Home Assistant, room is passed on as area
- Web interface in German and English, light and dark theme
- Export and import of the configuration, credentials optionally encrypted
- Update check against GitHub releases, or upload a firmware file

## First start

1. Power the device. Without Wi-Fi it opens the open setup network `xh16io-Setup` (no password) after 30 seconds. The setup network switches off as soon as Wi-Fi is connected.
2. Open `http://xh16io.local` or the IP address shown by your router and enter Wi-Fi and MQTT on the network page.

## Home Assistant integration

The module is found through MQTT discovery. Link its channels in Home Assistant with the **xtreme house** integration:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, custom repository).

## Development

- PlatformIO, board `d1_mini`: `pio run -e d1_mini`
- Optional `src/secrets.h` with `WIFI1_SSID`, `WIFI1_PASS`, `WIFI2_SSID`, `WIFI2_PASS`, `MQTT_HOST`, `MQTT_USER`, `MQTT_PASS` as start values. The file stays local (see `.gitignore`).
- The web installer serves `docs/firmware/xh16io.bin` from GitHub Pages. Copy the new build there with each release.

## License

Free for private use, commercial use only with permission. See [LICENSE](LICENSE). The logo is excluded.
