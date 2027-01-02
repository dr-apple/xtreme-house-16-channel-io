// xh16io - 16-Kanal-Eingang (MCP23017 an I2C, Wemos D1 mini / ESP8266)
// Eigene Firmware mit Weboberfläche, gleicher Aufbau wie das Relaismodul (relais16):
// Kanäle, WLAN, MQTT, Status, Export/Import und Update.
// Eingänge werden als binary_sensor per MQTT-Discovery an Home Assistant gemeldet.
// Die Relais-Firmware macht die Schaltung (z. B. Impuls für Summer, Fahrt für Rollladen).

#include <Arduino.h>
#include <Wire.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266WiFiMulti.h>
#include <ESP8266mDNS.h>
#include <host_name.h>
#include <ArduinoOTA.h>
#include <Updater.h>
#include <ESPAsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <PubSubClient.h>
#include <Schedule.h>
#include <StackThunk.h>
#include <ArduinoJson.h>
#include "ui.h"
#include <secure_io.h>
#include <web_auth.h>

// Optional, nur lokal (nicht im Repo): Startwerte für WLAN und MQTT beim ersten Start.
#if __has_include("secrets.h")
#include "secrets.h"
#define SEED_SSID1 WIFI1_SSID
#define SEED_PASS1 WIFI1_PASS
#define SEED_SSID2 WIFI2_SSID
#define SEED_PASS2 WIFI2_PASS
#define SEED_MQTT_HOST MQTT_HOST
#define SEED_MQTT_USER MQTT_USER
#define SEED_MQTT_PASS MQTT_PASS
#else
#define SEED_SSID1 ""
#define SEED_PASS1 ""
#define SEED_SSID2 ""
#define SEED_PASS2 ""
#define SEED_MQTT_HOST ""
#define SEED_MQTT_USER ""
#define SEED_MQTT_PASS ""
#endif

#define BASE_DEFAULT "xh16io"
#define FW_VERSION "0.1.44"
#define UPD_REPO "dr-apple/xtreme-house-16-channel-io"
#define FW_USER_AGENT "xh16io-firmware"
// Größerer Stapel für die Verschlüsselung, weil der Hardware-Timer für die Eingänge sie unterbricht
#define UPD_TLS_STACK 7200
#include <github_update.h>
#include <web_update.h>
#include <power_reset.h>
#include <wifi_rescue.h>
#include <wifi_scan.h>
#include <device_ip.h>
#include <device_button.h>

// MQTT-Kennung und Hostname: xh16io oder xh16io-<gerätename>
static String gBase = BASE_DEFAULT;
static String gMainName = "";  // Gerätename (leer = Standardname), bildet die MQTT-Kennung
static String gMainRoom = "";  // Raum des Hauptgeräts in HA
static const uint8_t NUM_CH = 16;
static uint8_t mcpAddr = 0x20;  // per Brücken am Modul 0x20 bis 0x27, s. mcpFind
static bool mcpFound = false;
static const uint32_t CFG_MAGIC = 0x494E3136;  // "IN16" - Kanalkonfig
static const uint32_t NET_MAGIC = 0x4E455431;  // "NET1" - WLAN/MQTT
static const int NET_OFF = 320;                // Offset nach der Kanalkonfig
static const uint32_t AP_AFTER_MS = 30000;     // ohne WLAN nach 30 s Setup-Netz öffnen
static const char *AP_SSID = "xh16io-Setup";

// Typen: 2 = Rollladen mit 2 Tastern (Auf/Zu), 3 = Taster Einzel, 4 = Taster Mehrfach, 5 = Rollladen mit 1 Taster
enum : uint8_t { TYPE_AUS = 0, TYPE_SCHALTER = 1, TYPE_ROLLLADEN = 2, TYPE_TASTER = 3, TYPE_TASTER_MEHR = 4, TYPE_ROLLLADEN1 = 5 };

struct Gewerk { const char *name; const char *icon; };
// Reihenfolge = gespeicherter Index. Neue Gewerke nur hinten anhängen.
static const Gewerk GEWERKE[] = {
    {"Licht", "mdi:lightbulb"},
    {"Heizlüfter", "mdi:heat-wave"},
    {"Elektrische Heizung", "mdi:radiator"},
    {"Ventilator", "mdi:fan"},
    {"Steckdose", "mdi:power-socket-de"},
    {"Pumpe", "mdi:pump"},
    {"Rollladen", "mdi:window-shutter"},
    {"Frei", "mdi:toggle-switch"},
    {"Garagentor", "mdi:garage"},
    {"Ventil", "mdi:valve"},
    {"Sirene", "mdi:alarm-light"},
    {"Lautsprecher", "mdi:speaker"},
    {"Subwoofer", "mdi:speaker-wireless"},
    {"Summer", "mdi:doorbell"},
    {"Türöffner", "mdi:door-open"},
    {"Leinwand", "mdi:projector-screen"},
    {"Licht dimmen", "mdi:lightbulb-on"},
    // Ab hier Melder: sie berichten einen Zustand, statt etwas zu schalten (isMelder)
    {"Tür", ""},  // ohne Symbol: Home Assistant zeigt dann offen und geschlossen verschieden an
    {"Fenster", ""},
    {"Tor", "mdi:gate"},
    {"Briefkasten", "mdi:mailbox"},
    {"Bewegungsmelder", ""},
};
static const uint8_t G_MELDER = 17, G_BEWEGUNG = 21;  // erstes Melder-Gewerk, Bewegungsmelder
static const char *const MELDER_CLASS[] = {"door", "window", "door", "opening", "motion"};
static const uint8_t NUM_GEW = sizeof(GEWERKE) / sizeof(GEWERKE[0]);
static const uint8_t G_SUMMER = 13;
static const uint8_t G_TUEROEFFNER = 14;

struct ChCfg {
  char name[13];
  uint8_t gewerk;
  uint8_t type;
  uint8_t laufzeit;     // Sekunden Auf (bzw. Impuls für Summer und Türöffner)
  uint8_t laufzeit_zu;  // Sekunden Zu (nur Rollladen)
};
struct Cfg {
  uint32_t magic;
  ChCfg ch[NUM_CH];
};
static Cfg cfg;

struct NetCfg {
  uint32_t magic;
  char ssid1[33];
  char pass1[65];
  char ssid2[33];
  char pass2[65];
  char mqttHost[65];
  uint16_t mqttPort;
  char mqttUser[33];
  char mqttPass[65];
};
static NetCfg net;

// Raum pro Kanal (= Gerät), für Home Assistant (suggested_area)
struct RoomCfgOld { uint32_t magic; char room[NUM_CH][17]; };  // bis 0.1.43, höchstens 16 Byte
struct RoomCfg { uint32_t magic; char room[NUM_CH][33]; };     // 24 Zeichen, Umlaute brauchen je 2 Byte
static RoomCfg dev;
static const int DEV_OFF = 700;     // alter Platz, wird weiter mitgeschrieben
static const int ROOM_OFF = 2200;   // neuer Platz hinter den Tasternamen (1700 bis 2104)
static const uint32_t ROOM_MAGIC = 0x524F4D31;  // "ROM1"
// Globale Tastereinstellungen
struct GlobalCfg { uint32_t magic; uint16_t holdMs; uint8_t longRelease; };
static GlobalCfg gl;
static const int GLOB_OFF = 1100;
// Kanalnamen bis 24 Zeichen, eigener Bereich, damit die übrigen EEPROM-Offsets (WLAN, Räume) gleich bleiben
struct NameX { uint32_t magic; char name[NUM_CH][25]; uint8_t inv[NUM_CH]; };  // inv: 1 = Auf/Zu vertauscht (Rollladen-Auf-Kanal) oder Kontakt umgekehrt (Melder)
static NameX nx;
static const int NMX_OFF = 1200;
static const uint32_t NMX_MAGIC = 0x4E4D5831;  // "NMX1"
// Tasternamen (Auf und Zu bei Rollladen/Leinwand), eigener Bereich ab 1700
struct TNameX { uint32_t magic; char tname[NUM_CH][25]; };
static TNameX tx;
static const int TNM_OFF = 1700;
// Passwort-Hash (49 Byte) im freien EEPROM-Bereich zwischen NMX und TNM
static const int AUTH_OFF = 1625;
static XhWebAuth auth;
static const uint32_t TNM_MAGIC = 0x544E4D31;  // "TNM1"
static const uint32_t GLOB_MAGIC = 0x474C4231;  // "GLB1"
static const uint32_t DEV_MAGIC = 0x44455632;  // "DEV2"

ESP8266WiFiMulti wifiMulti;
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
AsyncWebServer server(80);

static bool apOn = false;
static uint32_t wifiLostSince = 0;
static uint32_t lastWifiTry = 0;
static bool restartPending = false;
static uint32_t restartAt = 0;

// ---------------------------------------------------------------- MCP23017 (Eingänge)
// Register bei IOCON.BANK=0: IODIRA/B, GPPUA/B (Pull-up), GPIOA/B (Pegel)
static void mcpWrite(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(mcpAddr);
  Wire.write(reg);
  Wire.write(v);
  Wire.endTransmission();
}

// Adresse des Eingangs-Bausteins suchen. Direkt nach dem Einschalten antwortet er manchmal noch nicht
static void mcpFind() {
  for (uint8_t n = 0; n < 5 && !mcpFound; n++) {
    if (n) delay(50);
    for (uint8_t a = 0x20; a <= 0x27 && !mcpFound; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() != 0) continue;
      mcpAddr = a;
      mcpFound = true;
    }
  }
}

static void mcpInit() {
  Wire.begin(4, 5);  // SDA GPIO4, SCL GPIO5
  mcpFind();
  mcpWrite(0x00, 0xFF);  // IODIRA: alles Eingang
  mcpWrite(0x01, 0xFF);  // IODIRB
  mcpWrite(0x0C, 0xFF);  // GPPUA: Pull-up an
  mcpWrite(0x0D, 0xFF);  // GPPUB
}

// Kanal i (0..15) = Pin i: Kanal 1..8 = A0..A7, Kanal 9..16 = B0..B7
static bool mcpRead(uint8_t ab[2]) {
  Wire.beginTransmission(mcpAddr);
  Wire.write(0x12);  // GPIOA
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)mcpAddr, (uint8_t)2) != 2) return false;
  ab[0] = Wire.read();
  ab[1] = Wire.read();
  return true;
}

// ---------------------------------------------------------------- Kanal-Logik
// Testeingabe: simulierter Tastenzustand (POST /api/input, nur mit Anmeldung falls Passwort gesetzt)
static bool simSet[NUM_CH];
static bool simVal[NUM_CH];

static bool inOn[NUM_CH];     // entprellter Zustand: true = aktiv (Kontakt geschlossen / Taster gedrückt)
static uint8_t inCnt[NUM_CH];

static bool occupied(uint8_t i);

// Rollladen auf Kanal i: i = Auf-Eingang, i+1 = Zu-Eingang (eigener Eingang, kein Ausgang)
static bool isRollladen(uint8_t i) {
  return cfg.ch[i].type == TYPE_ROLLLADEN && i + 1 < NUM_CH && !occupied(i);
}
static bool occupied(uint8_t i) { return i > 0 && isRollladen(i - 1); }

// Eingang ist aktiv, wenn Kanal einen Typ hat oder als Zu-Eingang belegt ist
static bool enabled(uint8_t i) {
  return occupied(i) || cfg.ch[i].type != TYPE_AUS;
}
// Melder: Türen, Fenster und Bewegungsmelder melden offen/geschlossen bzw. Bewegung, nie Tastenmuster
static bool isMelder(uint8_t i) { return enabled(i) && !occupied(i) && cfg.ch[i].gewerk >= G_MELDER; }
// Zustand für Home Assistant. Tür, Fenster, Tor, Briefkasten: an = offen, normal ist der Kontakt bei geschlossener
// Tür geschlossen. Bewegungsmelder: an = Bewegung, normal schließt er dabei den Kontakt. inv dreht beides um
static bool melderOn(uint8_t i) { return inOn[i] == (nx.inv[i] == 1) ? cfg.ch[i].gewerk != G_BEWEGUNG : cfg.ch[i].gewerk == G_BEWEGUNG; }
// Taster senden Tastenmuster: Rollladen-Taster, Taster und der Zu-Eingang eines Rollladens
static bool isTaster(uint8_t i) {
  return enabled(i) && !isMelder(i) && (occupied(i) || cfg.ch[i].type >= TYPE_ROLLLADEN);
}
// Gewerke mit fester Gestenlogik (Einzel, Doppel, Lang immer): Licht dimmen und Rollladen
static const uint8_t GEW_LICHT_DIMM = 16, GEW_ROLLLADEN = 6;
static bool gestenFest(uint8_t i) {
  return cfg.ch[i].gewerk == GEW_LICHT_DIMM || cfg.ch[i].gewerk == GEW_ROLLLADEN;
}
// Mehrfach-Gesten: bei Rollladen-Typen und bei Licht/Rollladen immer, bei normalen Tastern nur wenn gewählt
static bool isMehrfach(uint8_t i) {
  if (occupied(i)) return false;
  const uint8_t t = cfg.ch[i].type;
  return t == TYPE_TASTER_MEHR || t == TYPE_ROLLLADEN || t == TYPE_ROLLLADEN1 || (t == TYPE_TASTER && gestenFest(i));
}

static String chId(uint8_t i) {
  char b[8];
  snprintf(b, sizeof(b), "ch%02u", i + 1);
  return String(b);
}
static String rlId(uint8_t i) {
  char b[8];
  snprintf(b, sizeof(b), "rl%02u", i + 1);
  return String(b);
}

// ---------------------------------------------------------------- Eingänge scannen
static void publishInput(uint8_t i);

// Tastenmuster: Einzel-, Doppel-, Dreifach- und Langdruck je Kanal
static const uint32_t GESTURE_GAP_MS = 400;  // Pause, nach der ein Muster abgeschlossen ist
static uint32_t pressAt[NUM_CH], releaseAt[NUM_CH];
static uint8_t clicks[NUM_CH];
static bool longSent[NUM_CH];
// Kombi: zwei Taster innerhalb von KOMBI_WINDOW_MS gedrückt -> Ereignis "kombi", beide Einzel-/Langaktionen entfallen
static const uint32_t KOMBI_WINDOW_MS = 300;
static bool kombiFlag[NUM_CH];

// Jedes Muster hat ein eigenes Topic, damit jede Entität nur ihren Typ bekommt
static void publishGesture(uint8_t i, const char *ev) {
  // HA-MQTT-Event erwartet JSON mit event_type (Klartext wird ignoriert)
  const String t = String(gBase) + "/" + chId(i) + "/event/" + ev;
  const String p = String("{\"event_type\":\"") + ev + "\"}";
  mqtt.publish(t.c_str(), p.c_str(), false);
  // Sammel-Topic für die xtreme-house-Integration: <Modul>/event mit {"ch":3,"event_type":"single"}
  const String all = String("{\"ch\":") + (i + 1) + ",\"event_type\":\"" + ev + "\"}";
  mqtt.publish((String(gBase) + "/event").c_str(), all.c_str(), false);
}

// Kombi-Ereignis für ein Taster-Paar (a < b), Sammel-Topic wie bei den Tastenmustern
static void publishKombi(uint8_t a, uint8_t b) {
  const String all = String("{\"ch\":") + (a + 1) + ",\"ch2\":" + (b + 1) + ",\"event_type\":\"kombi\"}";
  mqtt.publish((String(gBase) + "/event").c_str(), all.c_str(), false);
}

// Entprellung: Zustand muss 5 Scans (50 ms) stabil anliegen; danach Tastenmuster auswerten
static uint32_t lastInputAt = 0;  // letzte Änderung an einem Eingang
// Erst nach einigen Abtastungen steht fest, ob eine Tür offen ist. Vorher meldet ein Melder nichts,
// sonst sähe jeder Neustart kurz wie eine offene Tür aus
static uint8_t scanCount = 0;
static const uint8_t SCAN_READY = 10;
static void scanStep(uint16_t in, uint32_t now) {
  if (scanCount < SCAN_READY && ++scanCount == SCAN_READY)
    for (uint8_t i = 0; i < NUM_CH; i++)
      if (isMelder(i)) publishInput(i);
  for (uint8_t i = 0; i < NUM_CH; i++) {
    const bool active = (in >> i) & 1;
    if (active != inOn[i]) {
      if (++inCnt[i] >= 5) {
        inCnt[i] = 0;
        inOn[i] = active;
        lastInputAt = now;
        publishInput(i);
        if (active) {
          pressAt[i] = now;
          longSent[i] = false;
          if (isTaster(i)) {
            for (uint8_t j = 0; j < NUM_CH; j++) {
              if (j == i || !inOn[j] || !isTaster(j) || kombiFlag[j]) continue;
              if (now - pressAt[j] > KOMBI_WINDOW_MS) continue;
              kombiFlag[i] = kombiFlag[j] = true;
              clicks[i] = clicks[j] = 0;
              publishKombi(i < j ? i : j, i < j ? j : i);
              break;
            }
          }
        } else if (isTaster(i)) {
          releaseAt[i] = now;
          if (kombiFlag[i]) {
            // Teil eines Kombi-Drucks: keine Einzel-/Langaktion mehr, Sperre mit dem Loslassen aufheben
            kombiFlag[i] = false;
            clicks[i] = 0;
          } else if (!isMehrfach(i)) {
            // Einzel-Eingang: sofort senden, ohne Zeitprüfung und ohne Sperre
            publishGesture(i, "single");
          } else if (!longSent[i]) {
            if (gl.longRelease && now - pressAt[i] >= gl.holdMs) {
              publishGesture(i, "long");
              longSent[i] = true;
              clicks[i] = 0;
            } else {
              clicks[i]++;
            }
          }
        }
      }
    } else {
      inCnt[i] = 0;
    }
    if (!isMehrfach(i) || kombiFlag[i]) continue;
    if (inOn[i] && !longSent[i] && !gl.longRelease && now - pressAt[i] >= gl.holdMs) {
      publishGesture(i, "long");
      longSent[i] = true;
      clicks[i] = 0;
    }
    if (!inOn[i] && clicks[i] && now - releaseAt[i] >= GESTURE_GAP_MS) {
      publishGesture(i, clicks[i] == 1 ? "single" : (clicks[i] == 2 ? "double" : "triple"));
      clicks[i] = 0;
    }
  }
}

// Testimpulse über /api/input: n Klicks mit festen Zeiten, unabhängig von der Laufzeit im Netz
struct TestPulse {
  uint32_t start;
  uint16_t on, off;
  uint8_t ch, n;
};
static volatile TestPulse pulse;

// Gelesene Pegel in "Bit gesetzt = aktiv" umrechnen, Testeingaben haben Vorrang
static uint16_t IRAM_ATTR applySim(uint16_t in, uint32_t now) {
  for (uint8_t i = 0; i < NUM_CH; i++)
    if (simSet[i]) in = simVal[i] ? (in | (1 << i)) : (in & ~(1 << i));
  if (pulse.n && (int32_t)(now - pulse.start) >= 0) {
    uint32_t t = now - pulse.start;
    uint8_t k = 0;
    while (k < pulse.n && t >= (uint32_t)pulse.on + pulse.off) {
      t -= (uint32_t)pulse.on + pulse.off;
      k++;
    }
    if (k >= pulse.n) pulse.n = 0;
    else if (t < pulse.on) in |= 1 << pulse.ch;
  }
  return in;
}

// Merkliste der Abtastungen (gleiche Werte zusammengefasst). Zwei Hälften: der Timer schreibt in eine,
// ausgewertet wird die andere
struct Sample {
  uint32_t first, last;
  uint16_t in, n;
};
static const uint8_t SAMPLES = 32;
static Sample samples[2][SAMPLES];
static volatile uint8_t sampleCnt = 0;
static volatile uint8_t sampleBuf = 0;

static void IRAM_ATTR addSample(uint16_t in, uint32_t now) {
  Sample *s = samples[sampleBuf];
  const uint8_t c = sampleCnt;
  if (c && s[c - 1].in == in && s[c - 1].n < 0xFFFF) {
    s[c - 1].last = now;
    s[c - 1].n++;
  } else if (c < SAMPLES) {
    s[c].first = s[c].last = now;
    s[c].in = in;
    s[c].n = 1;
    sampleCnt = c + 1;
  }
}

// Gemerkte Abtastungen mit ihren echten Zeiten auswerten
static void evalSamples() {
  if (!sampleCnt) return;
  noInterrupts();
  const uint8_t buf = sampleBuf, cnt = sampleCnt;
  sampleBuf = buf ^ 1;
  sampleCnt = 0;
  interrupts();
  for (uint8_t k = 0; k < cnt; k++) {
    const Sample &s = samples[buf][k];
    for (uint16_t j = 0; j < s.n; j++)
      scanStep(s.in, s.n < 2 ? s.first : s.first + (uint32_t)((uint64_t)(s.last - s.first) * j / (s.n - 1)));
  }
}

// ---- Abtastung während der Update-Prüfung
// Deren Verschlüsselung rechnet bis zu 0,7 s ohne Pause, in der Zeit läuft nur ein Hardware-Timer. Er liest den
// MCP23017 selbst über I2C (Wire ist im Interrupt nicht erlaubt). Alles hier muss im IRAM liegen.
extern "C" void ets_delay_us(uint32_t us);
static const uint32_t I2C_SDA = 1 << 4, I2C_SCL = 1 << 5;
static volatile bool isrOn = false;
static volatile uint32_t isrLast = 0;
static volatile uint32_t isrErr = 0;     // Lesefehler, Diagnose in /api/state
static volatile uint32_t scanGapMax = 0;  // längste Pause zwischen zwei Abtastungen (ms)
static uint32_t tlsStackUsed = 0;         // belegter Stapel der Verschlüsselung (Byte)

static void IRAM_ATTR i2cBit(bool high) {
  if (high) GPEC = I2C_SDA;
  else GPES = I2C_SDA;
  ets_delay_us(1);
  GPEC = I2C_SCL;
  ets_delay_us(3);
  GPES = I2C_SCL;
  ets_delay_us(1);
}

static bool IRAM_ATTR i2cReadBit() {
  GPEC = I2C_SDA;
  ets_delay_us(1);
  GPEC = I2C_SCL;
  ets_delay_us(3);
  const bool v = GPI & I2C_SDA;
  GPES = I2C_SCL;
  ets_delay_us(1);
  return v;
}

static bool IRAM_ATTR i2cWrite(uint8_t v) {
  for (uint8_t k = 0; k < 8; k++, v <<= 1) i2cBit(v & 0x80);
  return !i2cReadBit();  // ACK
}

static uint8_t IRAM_ATTR i2cReadByte(bool ack) {
  uint8_t v = 0;
  for (uint8_t k = 0; k < 8; k++) v = (v << 1) | i2cReadBit();
  i2cBit(!ack);
  return v;
}

static void IRAM_ATTR i2cStart() {
  GPEC = I2C_SDA;
  ets_delay_us(1);
  GPEC = I2C_SCL;
  ets_delay_us(3);
  GPES = I2C_SDA;
  ets_delay_us(3);
  GPES = I2C_SCL;
  ets_delay_us(1);
}

static void IRAM_ATTR i2cStop() {
  GPES = I2C_SDA;
  ets_delay_us(1);
  GPEC = I2C_SCL;
  ets_delay_us(3);
  GPEC = I2C_SDA;
  ets_delay_us(3);
}

static bool IRAM_ATTR isrRead(uint8_t &a, uint8_t &b) {
  i2cStart();
  bool good = i2cWrite(mcpAddr << 1) && i2cWrite(0x12);  // ab GPIOA
  if (good) {
    i2cStart();
    good = i2cWrite((mcpAddr << 1) | 1);
    if (good) {
      a = i2cReadByte(true);
      b = i2cReadByte(false);
    }
  }
  i2cStop();
  return good;
}

static void IRAM_ATTR scanIsr() {
  const uint32_t now = millis();
  if (now - isrLast > scanGapMax) scanGapMax = now - isrLast;
  isrLast = now;
  uint8_t a, b;
  if (isrRead(a, b)) addSample(applySim(~(uint16_t)(a | (b << 8)), now), now);
  else isrErr = isrErr + 1;
}

static void isrStart() {
  GPOC = I2C_SDA | I2C_SCL;  // Ausgang = Low, Eingang = High über Pull-up
  isrLast = millis();
  isrOn = true;
  timer1_attachInterrupt(scanIsr);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_LOOP);
  timer1_write(50000);  // 10 ms
}

static void isrStop() {
  timer1_disable();
  timer1_detachInterrupt();
  isrOn = false;
}

// Aus loop(): alle 10 ms abtasten und auswerten
static void scanInputs() {
  static uint32_t lastScan = 0;
  if (isrOn) isrStop();
  const uint32_t now = millis();
  if (now - lastScan >= 10) {
    lastScan = now;
    uint8_t ab[2];
    if (mcpRead(ab)) addSample(applySim(~(uint16_t)(ab[0] | (ab[1] << 8)), now), now);
  }
  evalSamples();
}

// fn auf einem anderen Stapel ausführen (a12 bleibt über Aufrufe erhalten)
extern "C" void callOnStack(void (*fn)(), uint32_t sp);
__asm__(
    ".section .irom0.text\n"
    ".align 4\n"
    ".global callOnStack\n"
    ".type callOnStack, @function\n"
    "callOnStack:\n"
    "  addi a1, a1, -16\n"
    "  s32i a0, a1, 0\n"
    "  s32i a12, a1, 4\n"
    "  mov a12, a1\n"
    "  mov a1, a3\n"
    "  callx0 a2\n"
    "  mov a1, a12\n"
    "  l32i a12, a1, 4\n"
    "  l32i a0, a1, 0\n"
    "  addi a1, a1, 16\n"
    "  ret\n"
    ".size callOnStack, . - callOnStack\n"
    ".text\n");

static uint32_t heapMin = 0;  // kleinster freier Speicher während der Prüfung
static uint32_t checkInputAt = 0;  // lastInputAt beim Start der Prüfung

// Gesten auswerten und melden. Hat ein Eingang geschaltet, die Prüfung abbrechen: loop() muss wieder laufen,
// damit z. B. Dimmen durch Halten sofort reagiert. Nachgeholt wird sie, wenn 10 s lang niemand drückt
static void evalWhileChecking() {
  evalSamples();
  if (lastInputAt != checkInputAt) updAbort();
}

// Läuft bei jedem yield(). Nur während der Update-Prüfung nötig: startet den Timer und wertet zwischendurch aus.
// Rechnet gerade die Verschlüsselung, ist deren Stapel dafür zu knapp. Dann auf dem normalen Stapel unterhalb
// der Stelle auswerten, an der sie aufgerufen wurde
static bool scanWhileChecking() {
  if (updState != "checking") return true;
  if (stack_thunk_get_refcnt()) {
    const uint32_t sp = (uint32_t)__builtin_frame_address(0);
    if (sp >= (uint32_t)stack_thunk_ptr && sp <= (uint32_t)stack_thunk_top) {
      if (isrOn) callOnStack(evalWhileChecking, ((uint32_t)stack_thunk_save - 32) & ~15UL);
      return true;
    }
    uint32_t k = 0;  // unbenutzten Rest zählen
    const uint32_t words = (stack_thunk_ptr == updTlsStack ? UPD_TLS_STACK : 6200) / 4;
    while (k < words && stack_thunk_ptr[k] == 0xdeadbeef) k++;
    tlsStackUsed = max(tlsStackUsed, (words - k) * 4);
  }
  const uint32_t heap = ESP.getFreeHeap();
  if (!heapMin || heap < heapMin) heapMin = heap;
  if (!isrOn) {
    checkInputAt = lastInputAt;
    isrStart();
  }
  evalWhileChecking();
  return true;
}

// ---------------------------------------------------------------- MQTT-Ausgabe
static String availTopic() { return gBase + "/availability"; }

static void pub(const String &topic, const String &payload, bool retain = true) {
  // Jede Discovery-Nachricht bekommt das Verfügbarkeits-Topic, sonst zeigt HA bei einem Ausfall den alten Stand
  if (topic.startsWith("homeassistant/") && topic.endsWith("/config") && payload.startsWith("{")) {
    const String p = "{\"availability_topic\":\"" + availTopic() + "\"," + payload.substring(1);
    if (!mqtt.publish(topic.c_str(), p.c_str(), retain)) Serial.printf("MQTT zu lang: %s (%u)\n", topic.c_str(), p.length());
    return;
  }
  mqtt.publish(topic.c_str(), payload.c_str(), retain);
}

static void publishInput(uint8_t i) {
  if (!enabled(i)) return;
  const bool melder = isMelder(i);
  if (melder && scanCount < SCAN_READY) return;
  pub(String(gBase) + "/" + chId(i) + "/state", (melder ? melderOn(i) : inOn[i]) ? "ON" : "OFF");
}


// ---------------------------------------------------------------- Discovery
// Rolle eines Rollladen-/Leinwand-Eingangs ("Auf" oder "Zu"), leer bei anderen Kanälen.
// Der Auf-Kanal (Gerät) bestimmt Umkehr; der Zu-Kanal ist der zweite Eingang des Paares.
static String roleOf(uint8_t i) {
  const uint8_t m = occupied(i) ? i - 1 : i;
  if (!isRollladen(m)) return "";
  const bool isAuf = !occupied(i);
  const bool inv = nx.inv[m] == 1;
  return (isAuf != inv) ? String("Auf") : String("Zu");
}

// Tastername eines Rollladen-/Leinwand-Eingangs: eigener Name, sonst Auf/Zu
static String tasterName(uint8_t i) {
  const uint8_t m = occupied(i) ? i - 1 : i;
  if (!isRollladen(m)) return "";
  if (tx.tname[i][0]) return String(tx.tname[i]);
  return roleOf(i);
}

// Bereich: Raum des Kanals, sonst der Raum des Hauptgeräts
static String areaOf(uint8_t m) { return dev.room[m][0] ? String(dev.room[m]) : gMainRoom; }

// Taster, die sich im Namen nur durch Nummer, Lage oder Richtung unterscheiden, gehören zu einem Gerät: „Licht 1“ bis
// „Licht 4“ zu „Licht“, „Rollladen öffnen“ und „Rollladen schließen“ zu „Rollladen“. „Licht Stehlampe“ bleibt für sich.
// Name des gemeinsamen Geräts, leer = der Kanal bleibt für sich
static String groupName(uint8_t i) {
  const uint8_t t = cfg.ch[i].type;
  if (occupied(i) || (t != TYPE_TASTER && t != TYPE_TASTER_MEHR)) return "";
  const String n = nx.name[i];
  const int sp = n.lastIndexOf(' ');
  if (sp <= 0) return "";
  String last = n.substring(sp + 1);
  bool num = last.length() > 0;
  for (size_t k = 0; k < last.length(); k++) num = num && isDigit(last[k]);
  if (num) return n.substring(0, sp);
  last.toLowerCase();
  last.replace("Ö", "ö");
  static const char *const WORDS[] = {"links", "rechts", "oben", "unten", "vorne", "hinten", "mitte",
                                      "öffnen", "schließen", "schliessen", "auf", "zu", "hoch", "runter", "stopp", "stop",
                                      "left", "right", "top", "bottom", "open", "close", "up", "down"};
  for (const char *w : WORDS)
    if (last == w) return n.substring(0, sp);
  return "";
}

// Erster Kanal der Gruppe, seine Nummer steht in der Kennung des Geräts (_g03). Ohne Gruppe der Kanal selbst
static uint8_t groupLead(uint8_t i, bool *grouped = nullptr) {
  uint8_t lead = i, n = 0;
  const String name = groupName(i);
  if (name.length()) {
    const String area = areaOf(i);
    for (uint8_t j = NUM_CH; j-- > 0;)
      if (j == i || (cfg.ch[j].gewerk == cfg.ch[i].gewerk && groupName(j) == name && areaOf(j) == area)) lead = j, n++;
  }
  if (grouped) *grouped = n > 1;
  return n > 1 ? lead : i;
}

// Name des Kanals in seinem Gerät: „Licht 4“ im Gerät „Licht“ heißt „4“, in Home Assistant wieder „Licht 4“
static String nameInGroup(uint8_t i) {
  return String(nx.name[i]).substring(groupName(i).length() + 1);
}

// HA-Gerät eines Kanals: eigenes Gerät (Name = Kanalname) oder das gemeinsame seiner Gruppe
static String devJson(uint8_t i) {
  // Zu-Eingang eines Rollladens gehört zum Gerät des Auf-Kanals (ein Gerät je Rollladen)
  bool grouped;
  const uint8_t m = occupied(i) ? i - 1 : groupLead(i, &grouped);
  if (occupied(i)) grouped = false;
  const String model = isTaster(m)   ? String("Taster (") + GEWERKE[cfg.ch[m].gewerk].name + ")"
                       : isMelder(m) ? String("Melder (") + GEWERKE[cfg.ch[m].gewerk].name + ")"
                                     : String("16-Kanal Eingang");
  String s = String("\"device\":{\"identifiers\":[\"") + gBase + "_" + (grouped ? "g" + chId(m).substring(2) : chId(m)) +
             "\"],\"name\":\"" + (grouped ? groupName(i) : String(nx.name[m])) +
             "\",\"model\":\"" + model + "\",\"manufacturer\":\"xtreme house\"";
  const String area = areaOf(m);
  if (area.length()) s += ",\"suggested_area\":\"" + area + "\"";
  return s + "}";
}

static void clearTopic(const String &t) { mqtt.publish(t.c_str(), "", true); }

static void publishDiscovery(uint8_t i) {
  const String id = chId(i);
  const String rid = rlId(i);
  const String uid = String(gBase) + "_" + id;
  const String topic = "homeassistant/binary_sensor/" + uid + "/config";

  // Entitätsname = Rolle (Auf/Zu) bei Rollladen/Leinwand, sonst der Gerätename selbst (Einzeltaster, Schalter)
  bool grouped;
  groupLead(i, &grouped);
  const String tn = grouped ? nameInGroup(i) : tasterName(i);
  const String role = tn.length() ? String("\"name\":\"") + tn + "\"" : String("\"name\":null");
  if (enabled(i)) {
    String p = "{" + role + ",\"has_entity_name\":true,\"unique_id\":\"" + uid + "\",\"state_topic\":\"" + gBase + "/" + id +
               "/state\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",";
    const char *icon = isTaster(i) ? "mdi:gesture-tap-button" : GEWERKE[cfg.ch[i].gewerk].icon;
    if (isMelder(i)) p += String("\"device_class\":\"") + MELDER_CLASS[cfg.ch[i].gewerk - G_MELDER] + "\",";
    if (icon[0]) p += String("\"icon\":\"") + icon + "\",";
    p += devJson(i) + "}";
    pub(topic, p);
  } else {
    clearTopic(topic);
  }

  // Tastenmuster: je Muster eine eigene Event-Entität (Einzel immer, Doppel/Dreifach/Lang bei Mehrfach)
  static const char *ev[] = {"single", "double", "triple", "long"};
  static const char *label[] = {"Einzel", "Doppel", "Dreifach", "Lang"};
  for (uint8_t k = 0; k < 4; k++) {
    const String evTopic = "homeassistant/event/" + uid + "_" + ev[k] + "/config";
    const bool wanted = isTaster(i) && (k == 0 || isMehrfach(i));
    if (wanted) {
      pub(evTopic, "{\"name\":\"" + (tn.length() ? tn + " " : String("")) + label[k] + "\",\"has_entity_name\":true,\"unique_id\":\"" + uid + "_" + ev[k] +
                       "\",\"state_topic\":\"" + gBase + "/" + id + "/event/" + ev[k] + "\",\"event_types\":[\"" + ev[k] +
                       "\"],\"device_class\":\"button\",\"icon\":\"mdi:gesture-tap-button\"," + devJson(i) + "}");
    } else {
      clearTopic(evTopic);
    }
  }
  // Alte Entitäten: Sammel-Event und Laufzeit entfernen
  clearTopic("homeassistant/event/" + uid + "_muster/config");
  clearTopic("homeassistant/number/" + String(gBase) + "_" + rid + "_laufzeit/config");
  clearTopic("homeassistant/number/" + String(gBase) + "_" + rid + "_laufzeit_zu/config");
}

static void publishFwDiscovery();

static void publishAll() {
  publishFwDiscovery();
  for (uint8_t i = 0; i < NUM_CH; i++) {
    publishDiscovery(i);
    publishInput(i);
  }
}

// ---------------------------------------------------------------- Befehle (nur Laufzeit)

static void scheduleRestart();
static void onMessage(char *topic, byte *payload, unsigned int len) {
  if (String(topic) == xhRebootTopic(gBase)) {
    scheduleRestart();
    return;
  }
  // Sonst keine Befehle: der Eingang meldet nur Zustände und Tastenmuster
  (void)topic;
  (void)payload;
  (void)len;
}

// ---------------------------------------------------------------- Speicher
static void loadDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CFG_MAGIC;
  for (uint8_t i = 0; i < NUM_CH; i++) {
    snprintf(nx.name[i], sizeof(nx.name[i]), "Kanal %u", i + 1);
    nx.inv[i] = 0;
    tx.tname[i][0] = 0;
    cfg.ch[i].type = TYPE_AUS;
    cfg.ch[i].laufzeit = 5;
    cfg.ch[i].laufzeit_zu = 5;
  }
}

// Länge beim Kürzen auf max Byte, ohne ein Zeichen zu durchschneiden: halbe Umlaute sind kein gültiges UTF-8
static size_t utf8Cut(const String &s, size_t max) {
  size_t len = s.length();
  if (len <= max) return len;
  len = max;
  while (len && ((uint8_t)s[len] & 0xC0) == 0x80) len--;
  return len;
}

// Halben Umlaut am Ende entfernen, den Versionen bis 0.1.43 beim Kürzen gespeichert haben
static void fixUtf8End(char *s) {
  const size_t n = strlen(s);
  size_t i = n;
  while (i && ((uint8_t)s[i - 1] & 0xC0) == 0x80) i--;
  if (!i) return;
  const uint8_t c = s[i - 1];
  const size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
  if (need > 1 && n - (i - 1) < need) s[i - 1] = 0;
}

static void loadConfig() {
  EEPROM.get(0, cfg);
  if (cfg.magic != CFG_MAGIC) loadDefaults();
  // Lief vorher eine andere Firmware, kann ein Teil der Kanäle überschrieben sein. Ein unbekannter Typ oder ein
  // unbekanntes Gewerk führte beim Anmelden in Home Assistant zum Absturz, immer wieder. Solche Kanäle abschalten
  bool damaged = false;
  for (uint8_t i = 0; i < NUM_CH; i++) {
    ChCfg &c = cfg.ch[i];
    if (c.type <= TYPE_ROLLLADEN1 && c.gewerk < NUM_GEW) continue;
    damaged = true;
    memset(&c, 0, sizeof(c));
    c.laufzeit = c.laufzeit_zu = 5;
  }
  EEPROM.get(NMX_OFF, nx);
  if (nx.magic != NMX_MAGIC) {
    // Die langen Namen schreibt jede Version seit Langem mit. Fehlen sie auch, war hier eine fremde Firmware: alles neu
    if (damaged) loadDefaults();
    // Erste Umstellung: alte 12-Zeichen-Namen übernehmen
    for (uint8_t i = 0; i < NUM_CH; i++) {
      cfg.ch[i].name[12] = 0;
      snprintf(nx.name[i], sizeof(nx.name[i]), "%s", cfg.ch[i].name);
      nx.inv[i] = 0;
    }
    nx.magic = NMX_MAGIC;
  }
  for (uint8_t i = 0; i < NUM_CH; i++) nx.name[i][24] = 0, fixUtf8End(nx.name[i]);
  EEPROM.get(TNM_OFF, tx);
  if (tx.magic != TNM_MAGIC) {
    memset(tx.tname, 0, sizeof(tx.tname));
    tx.magic = TNM_MAGIC;
  }
  for (uint8_t i = 0; i < NUM_CH; i++) tx.tname[i][24] = 0, fixUtf8End(tx.tname[i]);
}

static void saveConfig() {
  cfg.magic = CFG_MAGIC;
  EEPROM.put(0, cfg);
  nx.magic = NMX_MAGIC;
  EEPROM.put(NMX_OFF, nx);
  tx.magic = TNM_MAGIC;
  EEPROM.put(TNM_OFF, tx);
  EEPROM.commit();
}

static void copyStr(char *dst, size_t n, const String &s) {
  memset(dst, 0, n);
  memcpy(dst, s.c_str(), utf8Cut(s, n - 1));
}

static void loadNet() {
  EEPROM.get(NET_OFF, net);
  if (net.magic != NET_MAGIC) {
    memset(&net, 0, sizeof(net));
    net.magic = NET_MAGIC;
    copyStr(net.ssid1, sizeof(net.ssid1), SEED_SSID1);
    copyStr(net.pass1, sizeof(net.pass1), SEED_PASS1);
    copyStr(net.ssid2, sizeof(net.ssid2), SEED_SSID2);
    copyStr(net.pass2, sizeof(net.pass2), SEED_PASS2);
    copyStr(net.mqttHost, sizeof(net.mqttHost), SEED_MQTT_HOST);
    copyStr(net.mqttUser, sizeof(net.mqttUser), SEED_MQTT_USER);
    copyStr(net.mqttPass, sizeof(net.mqttPass), SEED_MQTT_PASS);
    net.mqttPort = 1883;
  }
  if (net.mqttPort == 0) net.mqttPort = 1883;
}

static void loadDev() {
  EEPROM.get(ROOM_OFF, dev);
  if (dev.magic != ROOM_MAGIC) {
    // Erste Umstellung: Räume vom alten Platz übernehmen
    memset(&dev, 0, sizeof(dev));
    dev.magic = ROOM_MAGIC;
    RoomCfgOld old;
    EEPROM.get(DEV_OFF, old);
    if (old.magic == DEV_MAGIC)
      for (uint8_t i = 0; i < NUM_CH; i++) {
        old.room[i][16] = 0;
        copyStr(dev.room[i], sizeof(dev.room[i]), String(old.room[i]));
      }
  }
  for (uint8_t i = 0; i < NUM_CH; i++) dev.room[i][32] = 0, fixUtf8End(dev.room[i]);
}

static void saveDev() {
  dev.magic = ROOM_MAGIC;
  EEPROM.put(ROOM_OFF, dev);
  RoomCfgOld old;  // gekürzt für ältere Versionen
  old.magic = DEV_MAGIC;
  for (uint8_t i = 0; i < NUM_CH; i++) copyStr(old.room[i], sizeof(old.room[i]), String(dev.room[i]));
  EEPROM.put(DEV_OFF, old);
  EEPROM.commit();
}

static void saveNet() {
  net.magic = NET_MAGIC;
  EEPROM.put(NET_OFF, net);
  EEPROM.commit();
}

static void loadGlobal() {
  EEPROM.get(GLOB_OFF, gl);
  if (gl.magic != GLOB_MAGIC) {
    gl.magic = GLOB_MAGIC;
    gl.holdMs = 800;
    gl.longRelease = 0;
  }
  if (gl.holdMs < 100 || gl.holdMs > 5000) gl.holdMs = 800;
  gl.longRelease = gl.longRelease ? 1 : 0;
}

static void saveGlobal() {
  gl.magic = GLOB_MAGIC;
  EEPROM.put(GLOB_OFF, gl);
  EEPROM.commit();
}

// Haltezeit und Langdruck-Art (global); fehlende Felder bleiben unverändert
static void applyGlobalJson(JsonObjectConst d) {
  if (d.containsKey("hold")) {
    int v = d["hold"].as<int>();
    gl.holdMs = v < 100 ? 100 : (v > 5000 ? 5000 : v);
  }
  if (d.containsKey("longRelease")) gl.longRelease = d["longRelease"].as<bool>() ? 1 : 0;
  saveGlobal();
}

// ---------------------------------------------------------------- WLAN / Setup-Netz
static void wifiTick() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiLostSince = 0;
    if (apOn) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      apOn = false;
    }
    return;
  }
  if (!wifiLostSince) wifiLostSince = millis();
  const bool none = !net.ssid1[0] && !net.ssid2[0];
  if (!apOn && (none || millis() - wifiLostSince > AP_AFTER_MS)) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(AP_SSID);  // offen, nur solange kein WLAN verbunden ist
    apOn = true;
    Serial.println("Setup-Netz offen");
  }
  if (!none && !xhWifiScanBusy() && millis() - lastWifiTry > 10000) {
    lastWifiTry = millis();
    wifiMulti.run();
  }
}

// ---------------------------------------------------------------- MQTT-Verbindung
static uint32_t lastMqttTry = 0;

static void mqttConnectIfNeeded() {
  if (mqtt.connected()) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastMqttTry < 5000) return;
  lastMqttTry = millis();
  if (!net.mqttHost[0]) return;
  const String cid = String(gBase) + "-" + String(ESP.getChipId(), HEX);
  const char *user = net.mqttUser[0] ? net.mqttUser : nullptr;
  const char *pass = net.mqttPass[0] ? net.mqttPass : nullptr;
  // Letzter Wille: der Broker meldet "offline", sobald das Modul wegbleibt
  if (!mqtt.connect(cid.c_str(), user, pass, availTopic().c_str(), 0, true, "offline")) {
    Serial.printf("MQTT Fehler %d\n", mqtt.state());
    return;
  }
  Serial.println("MQTT verbunden");
  mqtt.subscribe((String(gBase) + "/#").c_str());
  publishAll();
  pub(availTopic(), "online");  // zuletzt, damit HA die Zustände schon kennt
}

// ---------------------------------------------------------------- Web-API
static void scheduleRestart() {
  restartPending = true;
  restartAt = millis() + 1500;
}

template <typename T>
static String jsonStr(const T &doc) {
  String s;
  serializeJson(doc, s);
  return s;
}

#define AUTH_OR_RETURN(req) if (!xhAuthOk(req, auth)) { xhAuthChallenge(req); return; }

// Die TLS-Verbindung der Update-Prüfung braucht fast den ganzen freien Speicher. Große JSON-Antworten
// währenddessen können zum Absturz führen, deshalb kurz ablehnen (die Weboberfläche fragt von selbst erneut).
static bool busyChecking(AsyncWebServerRequest *req) {
  if (updState != "checking") return false;
  req->send(503, "application/json", "{\"ok\":false,\"busy\":true}");
  return true;
}

static void sendState(AsyncWebServerRequest *req) {
  AUTH_OR_RETURN(req);
  if (busyChecking(req)) return;
  DynamicJsonDocument d(3072);
  JsonObject sys = d.createNestedObject("sys");
  sys["v"] = FW_VERSION;
  sys["up"] = millis() / 1000;
  sys["heap"] = ESP.getFreeHeap();
  sys["gap"] = scanGapMax;
  sys["i2cErr"] = isrErr;
  sys["stack"] = ESP.getFreeContStack();
  sys["tls"] = tlsStackUsed;
  sys["heapMin"] = heapMin;
  sys["sta"] = WiFi.status() == WL_CONNECTED;
  sys["ip"] = WiFi.localIP().toString();
  sys["ssid"] = WiFi.SSID();
  sys["rssi"] = WiFi.RSSI();
  sys["ap"] = apOn;
  sys["mqtt"] = mqtt.connected();
  sys["reset"] = ESP.getResetReason();
  sys["i2c"] = mcpFound ? mcpAddr : 0;  // 0 = Eingangs-Baustein nicht gefunden
  JsonArray ch = d.createNestedArray("ch");
  for (uint8_t i = 0; i < NUM_CH; i++) {
    JsonObject o = ch.createNestedObject();
    o["n"] = nx.name[i];
    o["t"] = cfg.ch[i].type;
    o["g"] = cfg.ch[i].gewerk;
    o["occ"] = occupied(i);
    o["rl"] = isRollladen(i);
    o["en"] = enabled(i);
    o["on"] = inOn[i];
    if (isMelder(i)) o["m"] = melderOn(i);  // Zustand wie in Home Assistant: offen bzw. Bewegung
  }
  req->send(200, "application/json", jsonStr(d));
}

static void sendConfig(AsyncWebServerRequest *req) {
  AUTH_OR_RETURN(req);
  if (busyChecking(req)) return;
  DynamicJsonDocument d(5120);
  d["id"] = gBase;
  d["name"] = gMainName;
  d["groom"] = gMainRoom;
  d["hold"] = gl.holdMs;
  d["longRelease"] = gl.longRelease ? true : false;
  JsonArray ch = d.createNestedArray("ch");
  for (uint8_t i = 0; i < NUM_CH; i++) {
    JsonObject o = ch.createNestedObject();
    o["t"] = cfg.ch[i].type;
    o["n"] = nx.name[i];
    o["g"] = cfg.ch[i].gewerk;
    o["r"] = dev.room[i];
    o["inv"] = nx.inv[i] == 1 ? 1 : 0;
    o["tn"] = tx.tname[i];
  }
  JsonObject nw = d.createNestedObject("net");
  nw["ssid1"] = net.ssid1;
  nw["ssid2"] = net.ssid2;
  nw["host"] = net.mqttHost;
  nw["port"] = net.mqttPort;
  nw["user"] = net.mqttUser;
  nw["hasPass1"] = net.pass1[0] != 0;
  nw["hasPass2"] = net.pass2[0] != 0;
  nw["hasMqttPass"] = net.mqttPass[0] != 0;
  req->send(200, "application/json", jsonStr(d));
}

// Body-Puffer für POST mit JSON. Die Bibliothek gibt _tempObject mit free() frei, daher malloc/free.
static void bodyCollect(AsyncWebServerRequest *req, uint8_t *data, size_t len, size_t index, size_t total) {
  if (total == 0 || total > 6144) return;
  if (index == 0) {
    if (req->_tempObject) free(req->_tempObject);
    req->_tempObject = malloc(total + 1);
  }
  if (!req->_tempObject) return;
  memcpy((uint8_t *)req->_tempObject + index, data, len);
  if (index + len >= total) ((char *)req->_tempObject)[total] = 0;
}

static String takeBody(AsyncWebServerRequest *req) {
  String s = req->_tempObject ? String((char *)req->_tempObject) : String();
  if (req->_tempObject) free(req->_tempObject);
  req->_tempObject = nullptr;
  return s;
}

static bool publishAllPending = false;
static String cleanName(const String &in);

// Raum je Kanal aus den Kanalobjekten ("r"); fehlt das Feld, bleibt der Raum unverändert
static void applyRoomsJson(JsonArrayConst ch) {
  for (uint8_t i = 0; i < NUM_CH && i < ch.size(); i++) {
    JsonObjectConst o = ch[i].as<JsonObjectConst>();
    if (o.isNull() || !o["r"].is<const char *>()) continue;
    copyStr(dev.room[i], sizeof(dev.room[i]), String(o["r"].as<const char *>()));
  }
}

static void applyChannelsJson(JsonArrayConst ch) {
  for (uint8_t i = 0; i < NUM_CH && i < ch.size(); i++) {
    JsonObjectConst o = ch[i].as<JsonObjectConst>();
    if (o.isNull()) continue;
    ChCfg &c = cfg.ch[i];
    if (o.containsKey("t")) c.type = o["t"].as<int>() % 6;
    if (o.containsKey("inv")) nx.inv[i] = o["inv"].as<int>() == 1 ? 1 : 0;
    if (o.containsKey("tn") && o["tn"].is<const char *>()) copyStr(tx.tname[i], sizeof(tx.tname[i]), cleanName(String(o["tn"].as<const char *>())));
    if (o.containsKey("n") && o["n"].is<const char *>()) copyStr(nx.name[i], sizeof(nx.name[i]), cleanName(String(o["n"].as<const char *>())));
    if (o.containsKey("g")) {
      int g = o["g"].as<int>();
      g = (g >= 0 && g < NUM_GEW) ? g : 0;
      // Wird aus einem Rollladen ein Melder, gilt das alte Auf/Zu vertauscht nicht mehr
      if (g >= G_MELDER && c.gewerk < G_MELDER && !o.containsKey("inv")) nx.inv[i] = 0;
      c.gewerk = g;
    }
    if (c.gewerk >= G_MELDER && c.type > TYPE_SCHALTER) c.type = TYPE_SCHALTER;
  }
}

// ---------------------------------------------------------------- Gerätename / MQTT-Kennung
struct NameCfg {
  uint32_t magic;
  char ort[24];     // nicht mehr benutzt, bleibt für die Speicherstruktur
  uint8_t longId;   // 1 = MQTT-Kennung aus dem ganzen Namen. War früher immer 0 (Ende von ort)
  char gname[25];   // Gerätename des Hauptgeräts
  char groom[25];   // Raum des Hauptgeräts
};
static const int NAME_OFF = 980;
static const uint32_t NAME_MAGIC = 0x4E414D31;  // "NAM1"
static_assert(NET_OFF >= (int)sizeof(Cfg) && DEV_OFF >= NET_OFF + (int)sizeof(NetCfg) && NAME_OFF >= DEV_OFF + (int)sizeof(RoomCfgOld), "EEPROM: Überlappung");
static_assert(GLOB_OFF >= NAME_OFF + (int)sizeof(NameCfg) && NMX_OFF >= GLOB_OFF + (int)sizeof(GlobalCfg) && AUTH_OFF >= NMX_OFF + (int)sizeof(NameX), "EEPROM: Überlappung");
static_assert(TNM_OFF >= AUTH_OFF + (int)sizeof(XhWebAuth) && ROOM_OFF >= TNM_OFF + (int)sizeof(TNameX) && ROOM_OFF + (int)sizeof(RoomCfg) <= 4096, "EEPROM: Überlappung");
static bool renamePending = false;
// Bis 0.1.37 hatte die Kennung höchstens 16 Zeichen vom Namen. Vorhandene Geräte behalten sie, damit in
// Home Assistant nichts neu entsteht. Erst ein neuer Name bekommt die volle Länge
static bool gLongId = false;
static const size_t SLUG_OLD = 16, SLUG_MAX = 48;

static String cleanName(const String &in) {
  String o;
  for (size_t i = 0; i < in.length() && o.length() < 64; i++) {
    const char c = in[i];
    if (c == '"' || c == '\\' || (uint8_t)c < 32) continue;
    o += c;
  }
  o.trim();
  o = o.substring(0, utf8Cut(o, 24));
  o.trim();
  return o;
}

// "Küche Ost" -> "kueche-ost", nur Kleinbuchstaben, Ziffern und Bindestrich
static String slugName(const String &in, size_t maxLen) {
  String s;
  bool dash = false;
  for (size_t i = 0; i < in.length() && s.length() < maxLen; i++) {
    const uint8_t c = in[i];
    if (c == 0xC3 && i + 1 < in.length()) {  // UTF-8 Umlaute
      const uint8_t d = in[++i];
      const char *r = nullptr;
      if (d == 0xA4 || d == 0x84) r = "ae";
      else if (d == 0xB6 || d == 0x96) r = "oe";
      else if (d == 0xBC || d == 0x9C) r = "ue";
      else if (d == 0x9F) r = "ss";
      if (r) { s += r; dash = false; }
      else if (!dash && s.length()) { s += '-'; dash = true; }
      continue;
    }
    if (c >= 'A' && c <= 'Z') { s += (char)(c + 32); dash = false; }
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { s += (char)c; dash = false; }
    else if (!dash && s.length()) { s += '-'; dash = true; }
  }
  while (s.length() && s[s.length() - 1] == '-') s.remove(s.length() - 1);
  return s;
}

static String baseFor(const String &name) {
  const String slug = slugName(name, gLongId ? SLUG_MAX : SLUG_OLD);
  return slug.length() ? String(BASE_DEFAULT) + "-" + slug : String(BASE_DEFAULT);
}

// Nicht beschriebene EEPROM-Bytes sind 0xFF: als leer werten
static String eepStr(const char *src, size_t n) {
  String s;
  for (size_t i = 0; i < n - 1 && src[i] && (uint8_t)src[i] != 0xFF; i++) s += src[i];
  return s;
}

static void loadName() {
  NameCfg n;
  EEPROM.get(NAME_OFF, n);
  gLongId = n.magic == NAME_MAGIC && n.longId == 1;
  if (n.magic == NAME_MAGIC) {
    gMainName = eepStr(n.gname, sizeof(n.gname));
    gMainRoom = eepStr(n.groom, sizeof(n.groom));
  } else {
    gMainName = "";
    gMainRoom = "";
  }
  gBase = baseFor(gMainName);
}

static void saveName(const String &mname, const String &mroom) {
  NameCfg n;
  memset(&n, 0, sizeof(n));
  n.magic = NAME_MAGIC;
  n.longId = gLongId ? 1 : 0;
  copyStr(n.gname, sizeof(n.gname), mname);
  copyStr(n.groom, sizeof(n.groom), mroom);
  EEPROM.put(NAME_OFF, n);
  EEPROM.commit();
}

static String mainTitle() {
  return gMainName.length() ? gMainName : String("16 Kanal Eingang");
}

// Alte Discovery-Einträge leeren, damit in HA keine Geister-Entitäten übrig bleiben
static void clearDiscovery(const String &base) {
  for (uint8_t i = 0; i < NUM_CH; i++) {
    clearTopic("homeassistant/binary_sensor/" + base + "_" + chId(i) + "/config");
    for (const char *e : {"single", "double", "triple", "long", "muster"})
      clearTopic("homeassistant/event/" + base + "_" + chId(i) + "_" + e + "/config");
    const String rid = rlId(i);
    clearTopic("homeassistant/number/" + base + "_" + rid + "_laufzeit/config");
    clearTopic("homeassistant/number/" + base + "_" + rid + "_laufzeit_zu/config");
  }
  clearTopic("homeassistant/update/" + base + "_fw/config");
  clearTopic(xhIpDiscoveryTopic(base));
  clearTopic(xhRebootDiscoveryTopic(base));
  for (uint8_t i = 0; i < NUM_CH; i++) clearTopic(base + "/" + chId(i) + "/state");
  clearTopic(base + "/fw/state");
  clearTopic(base + "/availability");
}

// Firmware-Stand für HA: installierte und neueste Version aus der GitHub-Prüfung
static void publishFwState() {
  const String latest = updLatest.length() ? updLatest : String(FW_VERSION);
  String p = String("{\"installed_version\":\"") + FW_VERSION + "\",\"latest_version\":\"" + latest +
             "\",\"release_url\":\"https://github.com/" UPD_REPO "/releases\",\"ip\":\"" +
             WiFi.localIP().toString() + "\"}";
  pub(gBase + "/fw/state", p);
}

static String mainArea() {
  return gMainRoom;
}

static void publishFwDiscovery() {
  String p = String("{\"name\":\"Firmware\",\"unique_id\":\"") + gBase + "_fw\",\"state_topic\":\"" + gBase +
             // "ip" im Status ist nur für den IP-Sensor, die Update-Entität lehnt unbekannte Felder ab
             "/fw/state\",\"value_template\":\"{{ dict(value_json.items()|rejectattr(0,'eq','ip'))|tojson }}\",\"entity_category\":\"config\",\"device_class\":\"firmware\",\"device\":{\"identifiers\":[\"" +
             gBase + "\"],\"name\":\"" + mainTitle() +
             "\",\"model\":\"16-Kanal Eingang\",\"manufacturer\":\"xtreme house\",\"sw_version\":\"" FW_VERSION "\"" +
             (mainArea().length() ? String(",\"suggested_area\":\"") + mainArea() + "\"" : String("")) + "}}";
  pub("homeassistant/update/" + gBase + "_fw/config", p);
  pub(xhIpDiscoveryTopic(gBase), xhIpDiscoveryPayload(gBase, mainTitle(), "16-Kanal Eingang", mainArea()));
  pub(xhRebootDiscoveryTopic(gBase), xhRebootDiscoveryPayload(gBase, mainTitle(), "16-Kanal Eingang", mainArea(), FW_VERSION));
  publishFwState();
}

static void applyConfig(AsyncWebServerRequest *req) {
  const String body = takeBody(req);
  if (busyChecking(req)) return;
  AUTH_OR_RETURN(req);
  DynamicJsonDocument d(6144);
  if (deserializeJson(d, body)) {
    req->send(400, "application/json", "{\"ok\":false}");
    return;
  }
  applyChannelsJson(d["ch"].as<JsonArray>());
  applyRoomsJson(d["ch"].as<JsonArray>());
  applyGlobalJson(d.as<JsonObjectConst>());
  saveDev();
  saveConfig();
  // Nicht hier veröffentlichen: MQTT-Ausgaben in der HTTP-Callback-Umgebung lösen einen Watchdog-Reset aus.
  if (d["name"].is<const char *>() || d["groom"].is<const char *>()) {
    const String nm = d["name"].is<const char *>() ? cleanName(String(d["name"].as<const char *>())) : gMainName;
    const String rm = d["groom"].is<const char *>() ? cleanName(String(d["groom"].as<const char *>())) : gMainRoom;
    if (nm != gMainName || rm != gMainRoom) {
      if (slugName(nm, SLUG_MAX) != slugName(gMainName, SLUG_MAX)) gLongId = true;
      const bool slugChanged = baseFor(nm) != gBase;  // nur dann neue MQTT-Kennung
      gMainName = nm;
      gMainRoom = rm;
      if (slugChanged) renamePending = true;
      else saveName(gMainName, gMainRoom);
    }
  }
  publishAllPending = true;
  if (renamePending) req->send(200, "application/json", "{\"ok\":true,\"restart\":true}");
  else req->send(200, "application/json", "{\"ok\":true}");
}

static void applyNetJson(JsonObjectConst d) {
  // Neues WLAN ohne Passwort: altes Passwort nicht übernehmen
  if (d.containsKey("ssid1")) {
    const String s = d["ssid1"].as<String>();
    if (s != String(net.ssid1)) net.pass1[0] = 0;
    copyStr(net.ssid1, sizeof(net.ssid1), s);
  }
  if (d.containsKey("ssid2")) {
    const String s = d["ssid2"].as<String>();
    if (s != String(net.ssid2)) net.pass2[0] = 0;
    copyStr(net.ssid2, sizeof(net.ssid2), s);
  }
  if (d.containsKey("pass1") && String(d["pass1"].as<String>()).length()) copyStr(net.pass1, sizeof(net.pass1), d["pass1"].as<String>());
  if (d.containsKey("pass2") && String(d["pass2"].as<String>()).length()) copyStr(net.pass2, sizeof(net.pass2), d["pass2"].as<String>());
  if (d.containsKey("host")) copyStr(net.mqttHost, sizeof(net.mqttHost), d["host"].as<String>());
  if (d.containsKey("port")) {
    int p = d["port"].as<int>();
    net.mqttPort = (p < 1 || p > 65535) ? 1883 : p;
  }
  if (d.containsKey("user")) copyStr(net.mqttUser, sizeof(net.mqttUser), d["user"].as<String>());
  if (d.containsKey("mqttPass") && String(d["mqttPass"].as<String>()).length())
    copyStr(net.mqttPass, sizeof(net.mqttPass), d["mqttPass"].as<String>());
}

static void applyNetwork(AsyncWebServerRequest *req) {
  const String body = takeBody(req);
  if (busyChecking(req)) return;
  AUTH_OR_RETURN(req);
  DynamicJsonDocument d(1024);
  if (deserializeJson(d, body)) {
    req->send(400, "application/json", "{\"ok\":false}");
    return;
  }
  const NetCfg before = net;
  applyNetJson(d.as<JsonObjectConst>());
  const bool changed = memcmp(&before, &net, sizeof(NetCfg)) != 0;
  saveNet();
  req->send(200, "application/json", "{\"ok\":true}");
  if (changed) scheduleRestart();
}

// ---------------------------------------------------------------- Export / Import
static String configPlainJson(bool secrets) {
  DynamicJsonDocument d(5120);
  d["hold"] = gl.holdMs;
  d["longRelease"] = gl.longRelease ? true : false;
  JsonArray ch = d.createNestedArray("ch");
  for (uint8_t i = 0; i < NUM_CH; i++) {
    JsonObject o = ch.createNestedObject();
    o["t"] = cfg.ch[i].type;
    o["n"] = nx.name[i];
    o["g"] = cfg.ch[i].gewerk;
    o["r"] = dev.room[i];
    o["inv"] = nx.inv[i] == 1 ? 1 : 0;
    o["tn"] = tx.tname[i];
  }
  if (secrets) {
    JsonObject nw = d.createNestedObject("net");
    nw["ssid1"] = net.ssid1;
    nw["pass1"] = net.pass1;
    nw["ssid2"] = net.ssid2;
    nw["pass2"] = net.pass2;
    nw["host"] = net.mqttHost;
    nw["port"] = net.mqttPort;
    nw["user"] = net.mqttUser;
    nw["mqttPass"] = net.mqttPass;
  }
  return jsonStr(d);
}

// Body: {"secrets":bool,"pass":"..."}. Antwort: Exportdatei als JSON.
static void applyExport(AsyncWebServerRequest *req) {
  const String body = takeBody(req);
  if (busyChecking(req)) return;
  AUTH_OR_RETURN(req);
  DynamicJsonDocument in(512);
  if (deserializeJson(in, body)) {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"body\"}");
    return;
  }
  const bool secrets = in["secrets"] | false;
  const String pass = in["pass"] | "";
  const String plain = configPlainJson(secrets);
  if (!secrets) {
    req->send(200, "application/json", "{\"format\":\"xh16io-config\",\"version\":1,\"encrypted\":false,\"config\":" + plain + "}");
    return;
  }
  if (pass.length() < 8) {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"pass\"}");
    return;
  }
  String s, iv, dt, mc;
  if (!sealConfig(pass, (const uint8_t *)plain.c_str(), plain.length(), s, iv, dt, mc)) {
    req->send(500, "application/json", "{\"ok\":false,\"err\":\"crypto\"}");
    return;
  }
  String out = "{\"format\":\"xh16io-config\",\"version\":1,\"encrypted\":true,\"kdf\":\"PBKDF2-HMAC-SHA256\",\"iter\":";
  out += String(KDF_ITER) + ",\"salt\":\"" + s + "\",\"iv\":\"" + iv + "\",\"data\":\"" + dt + "\",\"mac\":\"" + mc + "\"}";
  req->send(200, "application/json", out);
}

// Body: Exportdatei (verschlüsselt oder nicht) plus optional "pass".
static void applyImport(AsyncWebServerRequest *req) {
  const String body = takeBody(req);
  if (busyChecking(req)) return;
  AUTH_OR_RETURN(req);
  DynamicJsonDocument d(6144);
  if (deserializeJson(d, body) || String(d["format"] | "") != "xh16io-config") {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"format\"}");
    return;
  }
  DynamicJsonDocument pd(5120);
  JsonObjectConst root;
  if (d["encrypted"] | false) {
    const String pass = d["pass"] | "";
    const size_t cap = 3000;
    uint8_t *buf = (uint8_t *)malloc(cap);
    size_t len = 0;
    const bool ok = buf && openConfig(pass, d["salt"] | "", d["iv"] | "", d["data"] | "", d["mac"] | "", buf, cap, len);
    if (!ok) {
      if (buf) free(buf);
      req->send(403, "application/json", "{\"ok\":false,\"err\":\"pass\"}");
      return;
    }
    const DeserializationError e = deserializeJson(pd, buf, len);
    free(buf);
    if (e) {
      req->send(400, "application/json", "{\"ok\":false,\"err\":\"data\"}");
      return;
    }
    root = pd.as<JsonObjectConst>();
  } else {
    root = d["config"].as<JsonObjectConst>();
  }
  if (root.isNull()) {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"data\"}");
    return;
  }
  applyChannelsJson(root["ch"].as<JsonArrayConst>());
  applyRoomsJson(root["ch"].as<JsonArrayConst>());
  applyGlobalJson(root);
  saveDev();
  saveConfig();
  bool restart = false;
  if (root.containsKey("net")) {
    const NetCfg before = net;
    applyNetJson(root["net"].as<JsonObjectConst>());
    restart = memcmp(&before, &net, sizeof(NetCfg)) != 0;
    saveNet();
  }
  publishAllPending = true;
  req->send(200, "application/json", restart ? "{\"ok\":true,\"restart\":true}" : "{\"ok\":true,\"restart\":false}");
  if (restart) scheduleRestart();
}

static void applyPassword(AsyncWebServerRequest *req) {
  const String body = takeBody(req);
  AUTH_OR_RETURN(req);
  DynamicJsonDocument d(256);
  if (deserializeJson(d, body)) {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"body\"}");
    return;
  }
  const String pw = d["pw"] | "";
  if (pw.length() == 0) {
    auth.enabled = 0;
  } else if (pw.length() < 8) {
    req->send(400, "application/json", "{\"ok\":false,\"err\":\"short\"}");
    return;
  } else {
    if (os_get_random(auth.salt, sizeof(auth.salt)) != 0) {
      req->send(500, "application/json", "{\"ok\":false,\"err\":\"rand\"}");
      return;
    }
    xhPwHash(pw, auth.salt, auth.hash);
    auth.enabled = 1;
  }
  EEPROM.put(AUTH_OFF, auth);
  EEPROM.commit();
  req->send(200, "application/json", "{\"ok\":true}");
}

static void setupWeb() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *req) { xhSendUi(req, UI_PARTS, UI_PARTS_N); });

  // Alte Adressen weiterleiten
  server.on("/relais", HTTP_GET, [](AsyncWebServerRequest *req) { req->redirect("/#relais"); });
  server.on("/konfig", HTTP_GET, [](AsyncWebServerRequest *req) { req->redirect("/#konfig"); });
  server.on("/laufzeit", HTTP_GET, [](AsyncWebServerRequest *req) { req->redirect("/#konfig"); });

  server.on("/api/state", HTTP_GET, sendState);
  server.on("/api/config", HTTP_GET, sendConfig);
  server.on("/api/wifi", HTTP_GET, [](AsyncWebServerRequest *req) {
    AUTH_OR_RETURN(req);
    if (busyChecking(req)) return;
    xhWifiScanSend(req);
  });
  server.on("/api/config", HTTP_POST, applyConfig, nullptr, bodyCollect);
  server.on("/api/network", HTTP_POST, applyNetwork, nullptr, bodyCollect);
  server.on("/api/password", HTTP_POST, applyPassword, nullptr, bodyCollect);
  // Testeingabe: v=1 gedrückt, v=0 losgelassen, v=x zurück auf den echten Taster
  server.on("/api/input", HTTP_POST, [](AsyncWebServerRequest *req) {
    AUTH_OR_RETURN(req);
    if (!req->hasParam("ch") || !req->hasParam("v")) { req->send(400, "application/json", "{\"ok\":false}"); return; }
    const int ch = req->getParam("ch")->value().toInt();
    const String v = req->getParam("v")->value();
    if (ch < 1 || ch > NUM_CH) { req->send(400, "application/json", "{\"ok\":false}"); return; }
    if (req->hasParam("n")) {  // Klickfolge: v = Beginn in ms, n = Anzahl, on/off = Zeiten in ms
      const int on = req->hasParam("on") ? req->getParam("on")->value().toInt() : 130;
      const int off = req->hasParam("off") ? req->getParam("off")->value().toInt() : 100;
      noInterrupts();
      pulse.ch = ch - 1;
      pulse.on = constrain(on, 10, 10000);
      pulse.off = constrain(off, 10, 10000);
      pulse.start = millis() + constrain(v.toInt(), 0L, 60000L);
      pulse.n = constrain(req->getParam("n")->value().toInt(), 1L, 10L);
      interrupts();
      req->send(200, "application/json", "{\"ok\":true}");
      return;
    }
    if (v == "x") { simSet[ch - 1] = false; }
    else { simSet[ch - 1] = true; simVal[ch - 1] = (v == "1"); }
    req->send(200, "application/json", "{\"ok\":true}");
  });
  server.on("/api/reboot", HTTP_POST, [](AsyncWebServerRequest *req) {
    AUTH_OR_RETURN(req);
    req->send(200, "application/json", "{\"ok\":true}");
    scheduleRestart();
  });
  server.on("/api/export", HTTP_POST, applyExport, nullptr, bodyCollect);
  server.on("/api/import", HTTP_POST, applyImport, nullptr, bodyCollect);

  // GitHub-Update: Prüfung und Installation laufen in loop()
  server.on(
      "/api/update/check", HTTP_POST, [](AsyncWebServerRequest *req) {
      updCheckReq = true;
      req->send(200, "application/json", "{\"ok\":true}");
    });

  server.on("/api/update/info", HTTP_GET, [](AsyncWebServerRequest *req) {
    String s = String("{\"cur\":\"") + FW_VERSION + "\",\"latest\":\"" + updLatest +
               "\",\"avail\":" + (updAvail ? "true" : "false") + ",\"st\":\"" + updState +
               "\",\"url\":\"" + updUrl + "\",\"err\":\"" + updErr + "\"}";
    req->send(200, "application/json", s);
  });

  // Firmware-Update: .bin hochladen, danach Neustart
  xhUpdateRoute(server, [](AsyncWebServerRequest *req, bool antworten) {
    const bool ok = xhAuthOk(req, auth);
    if (!ok && antworten) xhAuthChallenge(req);
    return ok;
  }, scheduleRestart);

  server.onNotFound([](AsyncWebServerRequest *req) { req->send(404, "text/plain", "Not found"); });
  server.begin();
}

// ---------------------------------------------------------------- Setup / Loop
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nxh16io start, Version " FW_VERSION);
  // Ganzer Sektor. Bis 0.1.43 nur 2048: Die Tasternamen (bis 2104) passten nicht hinein und wurden nie gespeichert
  EEPROM.begin(4096);
  EEPROM.get(AUTH_OFF, auth);
  if (auth.enabled != 1) auth.enabled = 0;  // frisches EEPROM ist 0xFF
  loadConfig();
  loadNet();
  loadDev();
  loadName();
  loadGlobal();
  mcpInit();
  schedule_recurrent_function_us(scanWhileChecking, 10000);
  for (uint8_t i = 0; i < NUM_CH; i++) inOn[i] = false;
  // Fünfmal kurz Strom aus und ein: WLAN vergessen, danach öffnet das Gerät sein Setup-Netz.
  // Sektor 2 im sonst ungenutzten Dateisystem-Bereich
  const bool wifiForgotten = xhPowerReset(FS_PHYS_ADDR + 2 * XH_RESET_SECTOR);
  if (wifiForgotten) {
    memset(net.ssid1, 0, sizeof(net.ssid1));
    memset(net.pass1, 0, sizeof(net.pass1));
    memset(net.ssid2, 0, sizeof(net.ssid2));
    memset(net.pass2, 0, sizeof(net.pass2));
    saveNet();
    xhPowerResetDone();
    Serial.println("WLAN-Daten gelöscht");
  }
  WiFi.mode(WIFI_STA);
  if (wifiForgotten) {  // auch Zugangsdaten, die der Chip selbst gespeichert hat
    WiFi.persistent(true);
    WiFi.disconnect();
    WiFi.persistent(false);
  }
  xhHostBegin(gMainName.c_str(), gBase.c_str());
  WiFi.setAutoReconnect(true);
  if (net.ssid1[0]) wifiMulti.addAP(net.ssid1, net.pass1);
  if (net.ssid2[0]) wifiMulti.addAP(net.ssid2, net.pass2);
  mqtt.setServer(net.mqttHost, net.mqttPort);
  mqtt.setBufferSize(1280);
  mqtt.setCallback(onMessage);
  ArduinoOTA.begin(false);  // den Namensdienst startet xhHostTick()
  setupWeb();
}

void loop() {
  xhPowerResetLoop();
  wifiTick();
  xhWifiScanTick(true);  // die Suche von wifiMulti blockiert, läuft hier also nie gleichzeitig
  xhHostTick(gMainName.c_str(), gBase.c_str());
  ArduinoOTA.handle();
  mqttConnectIfNeeded();
  mqtt.loop();
  scanInputs();
  if (renamePending) {
    renamePending = false;
    if (mqtt.connected()) {
      clearDiscovery(gBase);  // solange der alte Name gilt
      mqtt.disconnect();      // sauber abmelden, sonst meldet der Broker die alte Kennung als "offline"
    }
    saveName(gMainName, gMainRoom);
    gBase = baseFor(gMainName);
    scheduleRestart();
    Serial.println("Gerätename geändert, Neustart");
  }
  {
    static uint32_t fwPubAt = 0;
    if (mqtt.connected() && millis() - fwPubAt > 60000) {
      fwPubAt = millis();
      publishFwState();
      pub(availTopic(), "online");
    }
  }
  if (publishAllPending && mqtt.connected()) {
    publishAllPending = false;
    publishAll();
  }
  // Die Prüfung blockiert loop() einige Sekunden. Taster liest solange ein Timer (scanIsr),
  // trotzdem erst starten, wenn 10 s lang kein Eingang geschaltet hat
  if (millis() - lastInputAt > 10000) updateTick();
  if (!restartPending && xhWifiRescue(net.ssid1[0] || net.ssid2[0], true)) scheduleRestart();
  if (restartPending && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
}
