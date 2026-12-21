# xtreme house 16 Channel I/O

[English](README.md) · **Deutsch**

[![Release](https://img.shields.io/github/v/release/dr-apple/xtreme-house-16-channel-io)](https://github.com/dr-apple/xtreme-house-16-channel-io/releases)
[![Platform](https://img.shields.io/badge/platform-ESP8266-informational.svg)](https://www.wemos.cc/en/latest/d1/d1_mini.html)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](https://www.home-assistant.io/integrations/mqtt/)

![xtreme house](brand/logo.png)

Eigene Firmware für ein 16-Kanal-Eingangsmodul (MCP23017 über I2C, Wemos D1 mini / ESP8266).
Konfiguration, WLAN, MQTT und Update laufen über die Weboberfläche, ohne ESPHome.

## Installation im Browser

**[Webinstaller öffnen](https://dr-apple.github.io/xtreme-house-16-channel-io/)** – funktioniert in Chrome oder Edge auf dem Computer. Board per USB-Datenkabel verbinden, Installation starten und den seriellen Port wählen. Deine gespeicherten Einstellungen bleiben erhalten.

## Funktionen

- 16 Kanäle: Schalter, Taster oder Rollladen (Auf/Zu-Eingänge, Laufzeit)
- Gewerke wie Licht, Ventilator, Sirene, Summer, Türöffner und Leinwand
- MQTT-Discovery für Home Assistant, der Raum wird als Bereich übergeben
- Weboberfläche auf Deutsch und Englisch, hell und dunkel
- Export und Import der Konfiguration, Zugangsdaten optional verschlüsselt
- Update-Prüfung gegen die GitHub-Releases oder Upload einer Firmware-Datei

## Erste Inbetriebnahme

1. Gerät mit Strom versorgen. Ohne WLAN öffnet es nach 30 s das offene Setup-Netz `xh16io-Setup` (ohne Passwort). Es schaltet sich ab, sobald ein WLAN verbunden ist.
2. Unter `http://xh16io.local` oder der IP-Adresse aus deinem Router die Netzwerk-Seite öffnen und WLAN und MQTT eintragen.

## Home-Assistant-Integration

Das Modul wird über MQTT-Discovery gefunden. Seine Kanäle verknüpfst du in Home Assistant mit der Integration **xtreme house**:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, benutzerdefiniertes Repository).

## Entwicklung

- PlatformIO, Board `d1_mini`: `pio run -e d1_mini`
- Optional `src/secrets.h` mit `WIFI1_SSID`, `WIFI1_PASS`, `WIFI2_SSID`, `WIFI2_PASS`, `MQTT_HOST`, `MQTT_USER`, `MQTT_PASS` als Startwerte. Die Datei bleibt lokal (siehe `.gitignore`).
- Der Webinstaller liefert `docs/firmware/xh16io.bin` über GitHub Pages aus. Bei jedem Release den neuen Build dorthin kopieren.

## Lizenz

Privat frei nutzbar, kommerzielle Nutzung nur mit Zustimmung. Siehe [LICENSE](LICENSE). Das Logo ist davon ausgenommen.
