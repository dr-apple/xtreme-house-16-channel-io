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
- Gewerke: Licht, Licht dimmen, Heizlüfter, Elektrische Heizung, Ventilator, Steckdose, Pumpe, Ventil, Rollladen, Garagentor, Leinwand, Sirene, Lautsprecher, Subwoofer, Summer, Türöffner, Frei
- Melder (ab 0.1.43): Tür, Fenster, Tor, Briefkasten und Bewegungsmelder, in Home Assistant als echte Sensoren mit offen/geschlossen bzw. Bewegung
- Gesten pro Eingang: einzeln, doppelt, dreifach, lang und Kombi (zwei Taster gleichzeitig)
- MQTT-Discovery für Home Assistant, der Raum wird als Bereich übergeben. Raumnamen dürfen 24 Zeichen lang sein (ab 0.1.44, vorher 16)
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

*Konfiguration*: Haltezeit für den Langdruck und die Art jedes Kanals (Aus, Schalter, Rollladen, Taster). Ein Rollladen kann zwei Taster oder einen haben:

![Konfiguration](docs/images/web-konfiguration.jpg)

### Türkontakte und Bewegungsmelder

Ab 0.1.43: Wähle als Gewerk *Tür*, *Fenster*, *Tor*, *Briefkasten* oder *Bewegungsmelder*. Der Kanal ist dann ein Melder und sendet keine Tastenmuster:

![Melder](docs/images/web-melder.jpg)

| Gewerk | Geräteklasse in HA | `ON` bedeutet |
|---|---|---|
| Tür, Tor | `door` | offen |
| Fenster | `window` | offen |
| Briefkasten | `opening` | offen |
| Bewegungsmelder | `motion` | Bewegung |

Normalerweise ist der Kontakt bei geschlossener Tür geschlossen, und ein Bewegungsmelder schließt ihn bei Bewegung. Ist es bei dir umgekehrt, stellst du das beim Kanal um. Nach einem Neustart meldet das Modul erst, wenn es den Kontakt sicher gelesen hat, eine geschlossene Tür erscheint also nicht kurz als offen.

## Erste Inbetriebnahme

1. Gerät mit Strom versorgen. Ohne WLAN öffnet es nach 30 s das offene Setup-Netz `xh16io-Setup` (ohne Passwort). Es schaltet sich ab, sobald ein WLAN verbunden ist.
2. Unter `http://xh16io.local` (mit eigenem Gerätenamen `http://<gerätename>.local`, z. B. `keller-verteiler.local`; bis 0.1.36 `http://xh16io-<name>.local`) oder der IP-Adresse aus deinem Router unter *Einstellungen → Netzwerk* WLAN und MQTT eintragen. *WLAN suchen* zeigt die Netze in der Nähe, antippen übernimmt den Namen (ab 0.1.35).

**Mehrere Module:** Die MQTT-Kennung wird aus dem Gerätenamen gebildet, jedes Modul braucht deshalb einen eigenen Namen. Bis 0.1.37 zählten nur die ersten 16 Zeichen, „16 Kanal Eingang Modul 2“ und „… Modul 3“ bekamen dieselbe Kennung. Ab 0.1.38 zählt der ganze Name. Vorhandene Geräte behalten nach dem Update ihre Kennung, bis du sie umbenennst. Beim Umbenennen entsteht in Home Assistant ein neues Gerät.

**Adresse des Eingangs-Bausteins:** Das Modul sucht den MCP23017 beim Start selbst auf den Adressen `0x20` bis `0x27` und nimmt den ersten, der antwortet (ab 0.1.42, vorher nur `0x20`). `GET /api/state` zeigt die Adresse unter `sys.i2c` als Dezimalzahl, `0` heißt: keiner gefunden, dann kommt kein Tastendruck an.

**WLAN zurücksetzen:** Fünfmal kurz hintereinander den Strom aus- und einschalten (jeweils unter 10 s). Nur die WLAN-Daten werden gelöscht, das Setup-Netz öffnet sich sofort (ab 0.1.35).

**Update-Prüfung vor 0.1.35:** GitHub hat am 26.12.2026 das Zertifikat gewechselt. Ältere Versionen melden beim Prüfen seitdem `http -1`. Dann einmal die neue Firmware-Datei unter *Einstellungen → Firmware* hochladen oder das Update in Home Assistant installieren.

**WLAN nicht wiedergefunden:** Findet das Modul 10 Minuten lang nicht ins WLAN zurück, startet es von selbst neu. Ist jemand mit dem Setup-Netz verbunden, wartet es (ab 0.1.36).

**Neustart bei der Update-Prüfung vor 0.1.36:** Mehrere gleichzeitige Zugriffe auf die Weboberfläche während der Prüfung konnten das Modul neu starten. Ab 0.1.36 behoben.

## Gesten

| Geste | Was das Modul meldet |
|---|---|
| einzeln | Ein kurzer Tastendruck |
| doppelt | Zwei kurze Tastendrücke schnell hintereinander |
| dreifach | Drei kurze Tastendrücke schnell hintereinander |
| lang | Taster länger als die Haltezeit gedrückt (Standard 800 ms, 100 bis 5000 ms einstellbar). Gemeldet wird nach Ablauf der Haltezeit oder erst beim Loslassen |
| kombi | Zwei Taster innerhalb von 300 ms gedrückt. Einzel- und Langaktionen dieser beiden Taster entfallen |

Zusätzlich hat jeder Eingang einen Sensor, der `on` ist, solange der Taster gedrückt wird. Damit lässt sich dimmen oder ein Rollladen fahren, solange man hält.

Bei Tastern mit mehreren Gesten wird *einzeln* erst nach einer Pause von 400 ms gemeldet, weil noch ein zweiter Druck folgen könnte. Einfache Taster melden sofort beim Loslassen.

So sieht ein Eingang in Home Assistant aus:

![Eingang in Home Assistant](docs/images/ha-eingang.png)

### Taster in Home Assistant

Ab 0.1.39 sind Taster in Home Assistant als Taster erkennbar: Die Gesten haben die Geräteklasse `button`, das Modell heißt „Taster (Licht)“ oder „Taster (Rollladen)“.

Taster, die sich im Namen nur am Ende durch Nummer, Lage oder Richtung unterscheiden, stehen in einem gemeinsamen Gerät. Raum und Gewerk müssen gleich sein:

| Kanäle im selben Raum | Gerät in Home Assistant |
|---|---|
| Licht 1, Licht 2, Licht 3, Licht 4 | **Licht** mit vier Tastern |
| Licht links, Licht rechts | **Licht** mit zwei Tastern |
| Rollladen öffnen, Rollladen schließen | **Rollladen** mit zwei Tastern |
| Licht Stehlampe | **Licht Stehlampe**, bleibt für sich |

Zusammengefasst wird bei Zahlen sowie links, rechts, oben, unten, vorne, hinten, mitte, öffnen, schließen, auf, zu, hoch, runter und stopp. Das gilt für die Art *Taster* (*Einzel* und *Mehrfach*), nicht für die Art *Rollladen*. Entity-IDs und MQTT-Topics bleiben gleich. Getestet mit Home Assistant 2026.12. Ältere Versionen hängen die Entitäten erst nach einem Neustart um oder sofort mit der Integration *xtreme house* ab 0.1.62.

## MQTT

| Topic | Inhalt |
|---|---|
| `xh16io/<kanal>/state` | `ON`/`OFF` des Eingangs (`<kanal>` ist der Kanal, z. B. `ch01`) |
| `xh16io/<kanal>/event/<geste>` | Eine Geste eines Kanals: `single`, `double`, `triple` oder `long` |
| `xh16io/event` | Alle Gesten als JSON, z. B. `{"ch":3,"event_type":"single"}` oder `{"ch":3,"ch2":4,"event_type":"kombi"}` |
| `xh16io/availability` | `online` oder `offline`, Home Assistant zeigt das Modul bei einem Ausfall als nicht verfügbar (ab 0.1.31) |
| `xh16io/fw/state` | Firmware-Information für Home Assistant |
| `xh16io/reboot/set` | Befehl `PRESS` startet das Modul neu |

Mit eigenem Gerätenamen beginnt jedes Topic mit `xh16io-<name>` statt `xh16io`.

## Home-Assistant-Integration

Das Modul wird über MQTT-Discovery gefunden. Seine Kanäle verknüpfst du in Home Assistant mit der Integration **xtreme house**:
[xtreme-house-integration](https://github.com/dr-apple/xtreme-house-integration) (HACS, benutzerdefiniertes Repository).

## HTTP-API

| Endpunkt | Methode | Zweck |
|---|---|---|
| `/api/state` | GET | Gerätezustand und Eingänge |
| `/api/input?ch=1&v=1` | POST | Eingang zum Testen simulieren: `v=1` gedrückt, `v=0` losgelassen, `v=x` Simulation beenden. Kanäle zählen ab **1** |
| `/api/input?ch=1&v=0&n=3&on=80&off=80` | POST | Klickfolge simulieren: `v` Beginn in ms, `n` Anzahl (1–10), `on`/`off` gedrückt/losgelassen in ms |
| `/api/config` | GET / POST | Konfiguration lesen und speichern |
| `/api/network` | POST | WLAN und MQTT speichern |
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
