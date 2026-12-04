#include "auth.h"

#include <Arduino.h>
#include <Preferences.h>
#include <bootloader_random.h>
#include <esp_random.h>

namespace core {

namespace {

constexpr size_t kTokenLen = 32;   // 32 hex chars = 128 bit
constexpr size_t kApPassLen = 14;  // ~ 80 bit from a 54-symbol alphabet
char g_token[kTokenLen + 1] = {0};
char g_ap_pass[kApPassLen + 1] = {0};
AccessMode g_mode = AccessMode::Open;

// Failed auth throttling (global, not per IP: simple and robust).
constexpr uint32_t kWindowMs = 60000;
constexpr uint32_t kMaxFailures = 10;
uint32_t g_fail_count = 0, g_window_start = 0, g_locked_until = 0, g_total_fail = 0;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

void randomHex(char* out, size_t n) {
  static const char hx[] = "0123456789abcdef";
  for (size_t i = 0; i < n; ++i) out[i] = hx[esp_random() & 0x0F];
  out[n] = 0;
}

void randomPassword(char* out, size_t n) {
  // No ambiguous characters (0/O, 1/l/I) – the password is typed from the OLED.
  static const char al[] = "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  const size_t m = sizeof(al) - 1;
  for (size_t i = 0; i < n; ++i) {
    uint32_t r;
    do { r = esp_random() & 0xFF; } while (r >= 256 - (256 % m));  // unbiased
    out[i] = al[r % m];
  }
  out[n] = 0;
}

bool store(const char* key, const char* v) {
  Preferences p;
  if (!p.begin("ms_auth", false)) return false;
  const bool ok = p.putString(key, v) == strlen(v);
  p.end();
  return ok;
}

}  // namespace

void authBegin() {
  // Must run before WiFi starts: without RF the hardware RNG needs the
  // bootloader entropy source (SAR ADC noise) to produce true random numbers.
  bootloader_random_enable();
  Preferences p;
  bool have_tok = false, have_ap = false;
  if (p.begin("ms_auth", true)) {
    // Preferences::getString() returns the length INCLUDING the terminating
    // NUL (nvs_get_str semantics) – compare the string length instead.
    // (Bug found on hardware 2026-12-01: secrets were regenerated on every boot.)
    have_tok = p.getString("token", g_token, sizeof(g_token)) > 0 && strlen(g_token) == kTokenLen;
    have_ap = p.getString("ap_pass", g_ap_pass, sizeof(g_ap_pass)) > 0 && strlen(g_ap_pass) == kApPassLen;
    g_mode = p.getUChar("mode", 0) == 1 ? AccessMode::Token : AccessMode::Open;
    p.end();
  }
  if (!have_tok) {
    randomHex(g_token, kTokenLen);
    store("token", g_token);
  }
  if (!have_ap) {
    randomPassword(g_ap_pass, kApPassLen);
    store("ap_pass", g_ap_pass);
  }
  bootloader_random_disable();
}

bool authCheckToken(const char* t, size_t len) {
  if (t == nullptr) return false;
  uint32_t diff = static_cast<uint32_t>(len ^ kTokenLen);
  for (size_t i = 0; i < kTokenLen; ++i) diff |= static_cast<uint8_t>((i < len ? t[i] : 0) ^ g_token[i]);
  return diff == 0;
}

const char* authApiToken() { return g_token; }
const char* authApPassword() { return g_ap_pass; }

// Rotation happens at runtime with WiFi running (RF on -> hardware RNG is
// true random according to ESP-IDF documentation).
bool authRotateToken() {
  char t[kTokenLen + 1];
  randomHex(t, kTokenLen);
  if (!store("token", t)) return false;
  memcpy(g_token, t, sizeof(t));
  return true;
}

bool authRotateApPassword() {
  char t[kApPassLen + 1];
  randomPassword(t, kApPassLen);
  if (!store("ap_pass", t)) return false;
  memcpy(g_ap_pass, t, sizeof(t));
  return true;
}

bool authLockedOut() {
  portENTER_CRITICAL(&g_mux);
  const bool l = g_locked_until && static_cast<int32_t>(millis() - g_locked_until) < 0;
  portEXIT_CRITICAL(&g_mux);
  return l;
}

void authRecordFailure() {
  portENTER_CRITICAL(&g_mux);
  const uint32_t now = millis();
  if (now - g_window_start > kWindowMs) {
    g_window_start = now;
    g_fail_count = 0;
  }
  g_total_fail++;
  if (++g_fail_count >= kMaxFailures) g_locked_until = now + kWindowMs;
  portEXIT_CRITICAL(&g_mux);
}

void authRecordSuccess() {}

uint32_t authFailures() { return g_total_fail; }

AccessMode authAccessMode() { return kTokenAuthEnabled ? g_mode : AccessMode::Open; }
const char* toString(AccessMode m) { return m == AccessMode::Token ? "token" : "open"; }

bool authSetAccessMode(AccessMode m) {
  Preferences p;
  if (!p.begin("ms_auth", false)) return false;
  const bool ok = p.putUChar("mode", static_cast<uint8_t>(m)) == 1;
  p.end();
  if (ok) g_mode = m;
  return ok;
}

}  // namespace core
