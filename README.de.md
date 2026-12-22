# xtreme house 16 Channel I/O

[English](README.md) · **Deutsch**

[![Release](https://img.shields.io/github/v/release/dr-apple/xtreme-house-16-channel-io)](https://github.com/dr-apple/xtreme-house-16-channel-io/releases)
[![Platform](https://img.shields.io/badge/platform-ESP8266-informational.svg)](https://www.wemos.cc/en/latest/d1/d1_mini.html)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](https://www.home-assistant.io/integrations/mqtt/)

![xtreme house](brand/logo.png)

Eigene Firmware für ein 16-Kanal-Eingangsmodul (MCP23017 über I2C, Wemos D1 mini / ESP8266).
Die 16 Eingänge sind Taster, Wandschalter oder Rollladen-Tasten. Das Modul meldet jede Geste (einzeln, doppelt, dreifach, lang, Kombi) an Home Assistant. Konfiguration, WLAN, MQTT und Update laufen über die Weboberfläche, ohne ESPHome.

## Installation im Browser

**[Webinstaller öffnen](https://dr-apple.github.io/xtreme-house-16-channel-io/)** – funktioniert in Chrome oder Edge auf dem Computer. Board per USB-Datenkabel verbinden, Installation starten und den seriellen Port wählen. Deine gespeicherten Einstellungen bleiben erhalten.

## Funktionen

- 16 Eingänge: Schalter, Taster oder Rollladen (Auf-/Zu-Eingänge mit Laufzeit)
- Gewerke: Licht (dimmen), Ventilator, Sirene, Summer, Türöffner, Leinwand, Steckdose, Pumpe, Ventil, Lautsprecher, Subwoofer
- Gesten pro Eingang: einzeln, doppelt, dreifach, lang (Start und Ende werden gemeldet) und Kombi (zwei Taster gleichzeitig)
- MQTT-Discovery für Home Assistant, der Raum wird als Bereich übergeben
- Weboberfläche auf Deutsch und Englisch, hell und dunkel
- Export und Import der Konfiguration, Zugangsdaten optional verschlüsselt
- Update-Prüfung gegen die GitHub-Releases oder Upload einer Firmware-Datei
- Neustart-Knopf in Home Assistant und über die Weboberfläche

## Weboberfläche

Die Eingänge mit Gewerk, Kanal und Taster-Art:

![Eingänge](docs/images/web-eingaenge.jpg)

Gerätestatus (Version, WLAN, IP, Signal, MQTT, Betriebszeit):

![Status](docs/images/web-status.jpg)

Einstellungen mit Konfiguration, Netzwerk, Sicherheit, Sicherung, Firmware und System:

![Einstellungen](docs/images/web-einstellungen.jpg)

## Erste Inbetriebnahme

1. Gerät mit Strom versorgen. Ohne WLAN öffnet es nach 30 s das offene Setup-Netz `xh16io-Setup` (ohne Passwort). Es schaltet sich ab, sobald ein WLAN verbunden ist.
2. Unter `http://xh16io.local` oder der IP-Adresse aus deinem Router die Netzwerk-Seite öffnen und WLAN und MQTT eintragen.

## Gesten

| Geste | Was das Modul meldet |
|---|---|
| einzeln | Ein kurzer Tastendruck |
| doppelt | Zwei kurze Tastendrücke schnell hintereinander |
| dreifach | Drei kurze Tastendrücke schnell hintereinander |
| lang | Ein Tastendruck, der länger dauert. Zusätzlich ein Sensor, der während des Haltens `on` ist |
| kombi | Zwei Taster innerhalb von 300 ms gedrückt. Einzel- und Langaktionen dieser beiden Taster entfallen |

Alle Gesten landen auf dem Sammel-Topic `<Modul>/event` als JSON, zum Beispiel `{"ch":3,"event_type":"single"}`. Die Integration [xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) nutzt dieses Topic.

## MQTT

| Topic | Inhalt |
|---|---|
| `xh16io/<kanal>/state` | `ON`/`OFF` des Eingangs (`<kanal>` ist der Kanal, z. B. `ch01`) |
| `xh16io/event` | Gesten als JSON (siehe oben) |
| `xh16io/fw/state` | Firmware-Information für Home Assistant |
| `xh16io/reboot/set` | Befehl `PRESS` startet das Modul neu |

## Home-Assistant-Integration

Das Modul wird über MQTT-Discovery gefunden. Seine Kanäle verknüpfst du in Home Assistant mit der Integration **xtreme house**:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, benutzerdefiniertes Repository).

## HTTP-API

| Endpunkt | Methode | Zweck |
|---|---|---|
| `/api/state` | GET | Gerätezustand und Eingänge |
| `/api/input?ch=` | GET | Zustand eines einzelnen Eingangs |
| `/api/config` | GET / POST | Konfiguration lesen und speichern |
| `/api/network` | GET / POST | WLAN und MQTT |
| `/api/update` | POST | Firmware-Datei hochladen (`firmware=@…`) |
| `/api/update/check`, `/api/update/info` | POST / GET | Update-Prüfung |
| `/api/reboot` | POST | Neustart |
| `/api/password` | POST | Passwort der Weboberfläche |
| `/api/export`, `/api/import` | POST | Konfiguration sichern und wiederherstellen |

## Entwicklung

- PlatformIO, Board `d1_mini`: `pio run -e d1_mini`
- Optional `src/secrets.h` mit `WIFI1_SSID`, `WIFI1_PASS`, `WIFI2_SSID`, `WIFI2_PASS`, `MQTT_HOST`, `MQTT_USER`, `MQTT_PASS` als Startwerte. Die Datei bleibt lokal (siehe `.gitignore`).
- Der Webinstaller liefert `docs/firmware/xh16io.bin` über GitHub Pages aus. Bei jedem Release den neuen Build dorthin kopieren.

## Lizenz

Privat frei nutzbar, kommerzielle Nutzung nur mit Zustimmung. Siehe [LICENSE](LICENSE). Das Logo ist davon ausgenommen.
