// Update-Prüfung über GitHub-Releases und Installation der Firmware-.bin.
// Läuft nur aus loop() heraus (kein Blockieren im HTTP-Handler).
#pragma once
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <Updater.h>
#include <ArduinoJson.h>
#include "trust_anchors.h"

#ifndef UPD_REPO
#define UPD_REPO "dr-apple/xtreme-house-16-channel-io"
#endif

// Zustand, den die Weboberfläche über /api/update/info abfragt.
// Die Installation läuft im Browser: der lädt die .bin von GitHub und schickt sie an /api/update.
static String updState = "idle";   // idle | checking | error
static String updLatest = "";      // neueste Version aus dem Release (z. B. 0.1.1)
static String updUrl = "";         // Download-Adresse der .bin
static String updErr = "";
static bool updAvail = false;
static int updPct = 0;
static bool updCheckReq = false;
static bool updAutoOn = true;
static uint32_t updNextAutoAt = 60000;  // erste Prüfung nach ca. 60 s, danach täglich

static BearSSL::X509List *updAnchors = nullptr;

// Beide Anker in einer PEM-Liste (BearSSL übernimmt jeden passenden Anker)
static BearSSL::X509List *anchors() {
  if (!updAnchors) {
    String pem = FPSTR(TA_SECTIGO_E46);
    pem += FPSTR(TA_ISRG_X1);
    updAnchors = new BearSSL::X509List(pem.c_str());
  }
  return updAnchors;
}

// "v0.1.2" / "0.1.2" -> 0x000102 (Major<<16 | Minor<<8 | Patch); 0 bei Fehler
static uint32_t verNum(const String &v) {
  String s = v;
  if (s.startsWith("v") || s.startsWith("V")) s = s.substring(1);
  int a = 0, b = 0, c = 0;
  if (sscanf(s.c_str(), "%d.%d.%d", &a, &b, &c) < 2) return 0;
  return ((uint32_t)a << 16) | ((uint32_t)b << 8) | (uint32_t)c;
}

static void updLog(const char *what) {
  Serial.printf("[update] %s\n", what);
}

static bool updCheck() {
  updState = "checking";
  updErr = "";
  updAvail = false;
  BearSSL::WiFiClientSecure cli;
  cli.setTrustAnchors(anchors());
  cli.setBufferSizes(2048, 1024);
  HTTPClient http;
  http.setTimeout(15000);
  String url = String("https://api.github.com/repos/") + UPD_REPO + "/releases/latest";
  if (!http.begin(cli, url)) { updState = "error"; updErr = "begin"; return false; }
  http.addHeader("User-Agent", "xh16io-firmware");
  http.addHeader("Accept", "application/vnd.github+json");
  const int code = http.GET();
  if (code != 200) {
    updState = "error";
    updErr = String("http ") + code;
    http.end();
    return false;
  }
  // Nur die benötigten Felder parsen, damit der Speicher reicht
  StaticJsonDocument<256> filter;
  filter["tag_name"] = true;
  filter["assets"][0]["name"] = true;
  filter["assets"][0]["browser_download_url"] = true;
  DynamicJsonDocument doc(1536);
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) { updState = "error"; updErr = "json"; return false; }

  updLatest = String(doc["tag_name"] | "");
  if (updLatest.startsWith("v")) updLatest = updLatest.substring(1);
  updUrl = "";
  for (JsonObject a : doc["assets"].as<JsonArray>()) {
    String n = String(a["name"] | "");
    if (n.endsWith(".bin")) { updUrl = String(a["browser_download_url"] | ""); break; }
  }
  const uint32_t cur = verNum(FW_VERSION), lat = verNum(updLatest);
  updAvail = lat > cur && updUrl.length() > 0;
  updState = "idle";
  updLog(updAvail ? "neue Version verfügbar" : "aktuell");
  return true;
}

// Aus loop() aufrufen
static void updateTick() {
  if (updAutoOn && WiFi.status() == WL_CONNECTED && (int32_t)(millis() - updNextAutoAt) >= 0 &&
      updState == "idle") {
    updNextAutoAt = millis() + 24UL * 3600UL * 1000UL;
    updCheckReq = true;
  }
  if (updCheckReq && updState != "checking") { updCheckReq = false; updCheck(); }
}
