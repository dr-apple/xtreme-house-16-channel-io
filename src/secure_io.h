// Verschlüsselung für Export/Import der Konfiguration.
// PBKDF2-HMAC-SHA256 (Passphrase -> Schlüssel), AES-256-CTR, HMAC-SHA256 (Encrypt-then-MAC).
// Krypto aus dem ESP8266-Core (BearSSL).
#pragma once
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <bearssl/bearssl.h>
#include <osapi.h>

static const uint32_t KDF_ITER = 2000;

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static String b64enc(const uint8_t *d, size_t n) {
  String out;
  out.reserve(((n + 2) / 3) * 4);
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16;
    if (i + 1 < n) v |= (uint32_t)d[i + 1] << 8;
    if (i + 2 < n) v |= d[i + 2];
    out += B64[(v >> 18) & 63];
    out += B64[(v >> 12) & 63];
    out += (i + 1 < n) ? B64[(v >> 6) & 63] : '=';
    out += (i + 2 < n) ? B64[v & 63] : '=';
  }
  return out;
}

// Gibt die Länge zurück, -1 bei ungültiger Eingabe. buf muss groß genug sein.
static int b64dec(const String &in, uint8_t *buf, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;
  for (size_t k = 0; k < in.length(); k++) {
    const char c = in[k];
    if (c == '=') break;
    const char *p = strchr(B64, c);
    if (!p || !c) return -1;
    acc = (acc << 6) | (uint32_t)(p - B64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= cap) return -1;
      buf[n++] = (acc >> bits) & 0xFF;
    }
  }
  return (int)n;
}

// PBKDF2-HMAC-SHA256
static void pbkdf2(const uint8_t *pass, size_t plen, const uint8_t *salt, size_t slen, uint32_t iter, uint8_t *out, size_t outlen) {
  br_hmac_key_context kc;
  br_hmac_key_init(&kc, &br_sha256_vtable, pass, plen);
  size_t done = 0;
  for (uint32_t block = 1; done < outlen; block++) {
    uint8_t u[32], t[32];
    br_hmac_context hc;
    br_hmac_init(&hc, &kc, 0);
    br_hmac_update(&hc, salt, slen);
    const uint8_t be[4] = {(uint8_t)(block >> 24), (uint8_t)(block >> 16), (uint8_t)(block >> 8), (uint8_t)block};
    br_hmac_update(&hc, be, 4);
    br_hmac_out(&hc, u);
    memcpy(t, u, 32);
    for (uint32_t j = 1; j < iter; j++) {
      br_hmac_init(&hc, &kc, 0);
      br_hmac_update(&hc, u, 32);
      br_hmac_out(&hc, u);
      for (int k = 0; k < 32; k++) t[k] ^= u[k];
      if ((j & 255) == 0) ESP.wdtFeed();
    }
    const size_t take = (outlen - done) < 32 ? (outlen - done) : 32;
    memcpy(out + done, t, take);
    done += take;
  }
}

// Verschlüsselt plain (Länge n). Ergebnis: Base64-Felder für die Datei. Gibt false bei Fehler zurück.
static bool sealConfig(const String &pass, const uint8_t *plain, size_t n, String &saltB64, String &ivB64, String &dataB64, String &macB64) {
  uint8_t salt[16], nonce[12], keys[64];
  if (os_get_random(salt, sizeof(salt)) != 0) return false;
  if (os_get_random(nonce, sizeof(nonce)) != 0) return false;
  pbkdf2((const uint8_t *)pass.c_str(), pass.length(), salt, sizeof(salt), KDF_ITER, keys, sizeof(keys));

  uint8_t *ct = (uint8_t *)malloc(n);
  if (!ct) return false;
  memcpy(ct, plain, n);
  br_aes_ct_ctr_keys ctr;
  br_aes_ct_ctr_init(&ctr, keys, 32);
  br_aes_ct_ctr_run(&ctr, nonce, 1, ct, n);

  uint8_t mac[32];
  br_hmac_key_context mk;
  br_hmac_key_init(&mk, &br_sha256_vtable, keys + 32, 32);
  br_hmac_context hc;
  br_hmac_init(&hc, &mk, 0);
  br_hmac_update(&hc, nonce, sizeof(nonce));
  br_hmac_update(&hc, ct, n);
  br_hmac_out(&hc, mac);

  saltB64 = b64enc(salt, sizeof(salt));
  ivB64 = b64enc(nonce, sizeof(nonce));
  dataB64 = b64enc(ct, n);
  macB64 = b64enc(mac, sizeof(mac));
  free(ct);
  return true;
}

// Entschlüsselt. Ergebnis in out (Länge outLen). false bei falscher Passphrase oder beschädigter Datei.
static bool openConfig(const String &pass, const String &saltB64, const String &ivB64, const String &dataB64, const String &macB64,
                       uint8_t *out, size_t cap, size_t &outLen) {
  uint8_t salt[32], nonce[16], mac[40], keys[64];
  const int sl = b64dec(saltB64, salt, sizeof(salt));
  const int il = b64dec(ivB64, nonce, sizeof(nonce));
  const int ml = b64dec(macB64, mac, sizeof(mac));
  if (sl <= 0 || il != 12 || ml != 32) return false;
  pbkdf2((const uint8_t *)pass.c_str(), pass.length(), salt, sl, KDF_ITER, keys, sizeof(keys));

  const int dl = b64dec(dataB64, out, cap);
  if (dl < 0) return false;

  uint8_t calc[32];
  br_hmac_key_context mk;
  br_hmac_key_init(&mk, &br_sha256_vtable, keys + 32, 32);
  br_hmac_context hc;
  br_hmac_init(&hc, &mk, 0);
  br_hmac_update(&hc, nonce, 12);
  br_hmac_update(&hc, out, dl);
  br_hmac_out(&hc, calc);
  uint8_t diff = 0;
  for (int k = 0; k < 32; k++) diff |= calc[k] ^ mac[k];
  if (diff != 0) return false;

  br_aes_ct_ctr_keys ctr;
  br_aes_ct_ctr_init(&ctr, keys, 32);
  br_aes_ct_ctr_run(&ctr, nonce, 1, out, dl);
  outLen = dl;
  return true;
}
