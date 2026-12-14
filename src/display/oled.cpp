#include "oled.h"
#include "fw_version.h"

#include <Arduino.h>
#include <Preferences.h>
#include <memory>
#include <new>
#include <SH1106Wire.h>
#include <SSD1306Wire.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_timer.h>
#include <qrcode.h>  // ESP-IDF component (Nayuki qrcodegen), part of the Arduino core libs
#include <string.h>
#include <time.h>

#include "board_profile.h"
#include "core/auth.h"
#include "board/power.h"
#include "core/ota.h"
#include "core/ota_online.h"
#include "core/gpio_check.h"
#include "mqtt/mqtt_service.h"
#include "network/net_manager.h"
#include "oled_logo.h"
#include "scanner/meters.h"
#include "scanner/radio_task.h"
#include "scanner/rx_types.h"
#include "storage/sd_log.h"
#include "wmbus_records.h"
#include <math.h>

namespace display {

namespace {

constexpr const char* kNs = "ms_disp";
// 2 (0.9.14): pages "consumption" and "chart"; version-1 settings get both
// switched on (same struct layout, see loadConfig).
// 3 (1.0.0-beta.7): page "power"; older settings get it switched on. It is
// only shown on boards with a battery reading.
constexpr uint8_t kCfgVersion = 3;

enum class Power : uint8_t { AlwaysOn = 0, Timeout = 1, OnDemand = 2 };
enum Page : uint8_t { PgOverview = 0, PgMeters, PgRadio, PgNetwork, PgSystem, PgConsumption, PgChart, PgPower, PgCount };
const char* const kPageKeys[PgCount] = {"overview", "meters", "radio", "network", "system", "consumption", "chart", "power"};
static_assert(PgCount <= 8, "pages are a uint8_t bit mask");
constexpr uint8_t kAllPages = (1u << PgCount) - 1;
// Shown only during the first WLAN setup (no client network configured, AP
// with the generated password) and then exclusively (D39): logo with name and
// version, AP name with password, QR code for joining the AP. Not part of the
// user's page selection; they rotate regardless of the display settings.
constexpr uint8_t kPgSetup = 0xFE;      // AP name and password
constexpr uint8_t kPgSetupLogo = 0xFD;  // logo, version
constexpr uint8_t kPgSetupQr = 0xFC;    // WLAN QR code
constexpr uint32_t kSplashMs = 2500;    // logo after power-on
// QR code: version 3 (29 modules) at 2 px fills a 64 px display. The WLAN
// string with the default AP name and the 14 character password needs ~47
// bytes, version 3 holds 53 (ECC level L). Longer texts: no QR page.
constexpr int kQrMaxVersion = 3;
constexpr int kQrMaxSize = 4 * kQrMaxVersion + 17;
const char* const kPowerKeys[] = {"always_on", "timeout", "on_demand"};

struct Config {
  uint8_t version = kCfgVersion;
  bool enabled = true;
  bool custom_hw = false;   // false: board profile OLED
  uint8_t driver = 0;       // 0 SSD1306, 1 SH1106
  uint8_t geometry = 0;     // 0 128x64, 1 128x32
  int8_t sda = -1, scl = -1, rst = -1;
  uint8_t addr = 0;         // 0 = auto (0x3C, 0x3D)
  uint32_t i2c_hz = 400000;
  bool flip = true;         // rotate 180° (board OLED is mounted upside down)
  bool invert = false;
  uint8_t contrast = 160;
  uint8_t pages = kAllPages; // bit per Page
  uint8_t page_s = 6;       // dwell time per page
  bool rotate = true;       // change pages automatically
  uint8_t power = 0;        // Power
  uint16_t timeout_s = 60;  // on-time after wake (Timeout / OnDemand)
  bool wake_on_telegram = true;
  bool night = false;
  uint16_t night_from = 22 * 60, night_to = 6 * 60;  // minutes of local time
  bool night_dim = true;    // dim instead of off
  bool shift = true;        // burn-in protection: move content by 1 px
  int8_t btn = -1;
  bool btn_active_low = true;
  uint8_t btn_pull = 1;     // 0 none, 1 up, 2 down
};

// ---- shared state (g_mux) ------------------------------------------------------
SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(g_mux, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};
Config g_cfg;            // stored configuration
uint32_t g_cfg_gen = 1;  // incremented on change
core::HwDiag* g_hw = nullptr;
volatile uint8_t g_req_action = 0;  // 1 next 2 prev 3 wake 4 off 5 test

struct ScanJob {
  uint32_t id = 0;
  bool pending = false, running = false, done = false;
  int8_t sda = -1, scl = -1;
  uint8_t found[16];
  uint8_t n = 0;
  const char* error = nullptr;
};
ScanJob g_scan;
uint32_t g_next_job = 2000000;

// status published by the task (g_mux)
struct Status {
  const char* state = "starting";  // on, off, disabled, not_found, starting
  bool present = false;
  uint8_t addr = 0;
  int8_t sda = -1, scl = -1, rst = -1;
  uint8_t driver = 0, geometry = 0;
  uint8_t page = 0, page_count = 0;
  char page_name[24] = {0};
  uint32_t awake_remaining_ms = 0;
  bool night_active = false;
  bool button_pressed = false;
  uint32_t button_presses = 0;
};
Status g_st;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool isPico() { return strstr(ESP.getChipModel(), "PICO") != nullptr; }

// Pin validation: chip-aware rules in core/gpio_check (0.9.14).
// The display may share the I2C bus of the board's PMU (T-Beam): SDA/SCL there are allowed.
inline const char* pinProblem(int pin, bool need_output) {
  const auto& p = board::profile();
  if (need_output && power::pmuPin(pin) && (pin == p.i2c_sda || pin == p.i2c_scl)) return nullptr;
  return core::gpioProblem(pin, need_output);
}
inline const char* pinWarning(int pin) { return core::gpioWarning(pin); }

// Effective hardware (board profile or custom).
struct Hw {
  bool usable;
  uint8_t driver, geometry, addr;
  int8_t sda, scl, rst;
  uint32_t hz;
};
Hw effectiveHw(const Config& c) {
  Hw h{};
  if (c.custom_hw) {
    h = {c.sda >= 0 && c.scl >= 0, c.driver, c.geometry, c.addr, c.sda, c.scl, c.rst, c.i2c_hz};
  } else {
    const auto& p = board::profile();
    int8_t rst = p.oled_rst;
    if (isPico() && (rst == 16 || rst == 17)) rst = -1;  // never drive embedded flash lines
    h = {p.i2c_sda >= 0 && p.i2c_scl >= 0, 0, 0, 0, p.i2c_sda, p.i2c_scl, rst, 400000};
  }
  return h;
}

// ---- persistence ---------------------------------------------------------------------
void loadConfig(Config& c) {
  c = Config{};
  Preferences p;
  if (!p.begin(kNs, true)) return;
  Config t;
  const size_t n = p.getBytes("cfg", &t, sizeof(t));
  p.end();
  if (n != sizeof(t)) return;
  if (t.version == 1) {  // 0.9.13 and older: the consumption pages are new
    t.pages |= (1u << PgConsumption) | (1u << PgChart);
    t.version = 2;
  }
  if (t.version == 2) {  // 1.0.0-beta.6 and older: the power page is new
    t.pages |= 1u << PgPower;
    t.version = kCfgVersion;
  }
  if (t.version == kCfgVersion) c = t;
}

bool saveConfig(const Config& c) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("cfg", &c, sizeof(c)) == sizeof(c);
  p.end();
  return ok;
}

// ---- I2C helpers (task / early boot only) -----------------------------------------------
void pulseReset(int8_t rst) {
  if (rst < 0) return;
  pinMode(rst, OUTPUT);
  digitalWrite(rst, LOW);
  delay(2);
  digitalWrite(rst, HIGH);
  delay(2);
}

uint8_t probeAddr(const Hw& h) {
  if (!h.usable) return 0;
  Wire.begin(h.sda, h.scl, h.hz);
  Wire.setTimeOut(20);
  uint8_t found = 0;
  const uint8_t cands[2] = {h.addr ? h.addr : static_cast<uint8_t>(0x3C), static_cast<uint8_t>(0x3D)};
  for (size_t i = 0; i < (h.addr ? 1u : 2u); ++i) {
    Wire.beginTransmission(cands[i]);
    if (Wire.endTransmission() == 0) {
      found = cands[i];
      break;
    }
  }
  Wire.end();
  return found;
}

// ---- display task state ---------------------------------------------------------------
OLEDDisplay* g_oled = nullptr;
Config g_tc;                 // config copy used by the task
uint32_t g_tc_gen = 0;
Hw g_hwt{};
bool g_present = false;
bool g_on = false;
uint8_t g_contrast_applied = 0;
uint32_t g_awake_until = 0;  // Timeout / OnDemand: shown until (uptime ms)
bool g_manual_off = false;
uint8_t g_page = 0;          // index into the flattened page list
uint32_t g_page_since = 0;
uint32_t g_pause_rotate_until = 0;
uint32_t g_test_until = 0;
uint32_t g_last_draw = 0;
uint32_t g_own_seen = 0;
int8_t g_btn_pin = -1;
bool g_btn_last = false;
uint32_t g_btn_change = 0, g_btn_down_at = 0;
bool g_btn_long_fired = false;
int g_ox = 0, g_oy = 0;      // pixel shift
int g_h = 64;

uint32_t g_splash_until = 0;  // boot logo shown until (uptime ms)
bool g_setup = false;         // first setup: only the setup pages
bool g_setup_open = false;    // setup WLAN without a password
char g_setup_ssid[33] = {0}, g_setup_ip[16] = {0};

// Cached QR code of the WLAN login (regenerated only when SSID/password change).
struct QrCache {
  char text[112] = {0};
  bool tried = false;
  uint8_t size = 0;  // 0 = no code (too long / error)
  uint8_t bits[(kQrMaxSize * kQrMaxSize + 7) / 8] = {0};
};
QrCache g_qr;

void qrStore(esp_qrcode_handle_t q) {  // esp_qrcode display callback
  const int n = esp_qrcode_get_size(q);
  if (n <= 0 || n > kQrMaxSize) return;
  memset(g_qr.bits, 0, sizeof(g_qr.bits));
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x)
      if (esp_qrcode_get_module(q, x, y)) g_qr.bits[(y * n + x) / 8] |= 1u << ((y * n + x) % 8);
  g_qr.size = static_cast<uint8_t>(n);
}

// WIFI: URI as read by the Android/iOS cameras; \ ; , : " are escaped.
void qrAppendEscaped(char* out, size_t n, const char* in) {
  size_t k = strlen(out);
  for (; *in && k + 2 < n; ++in) {
    if (strchr("\\;,:\"", *in)) out[k++] = '\\';
    out[k++] = *in;
  }
  out[k] = 0;
}

void updateQr(const char* ssid, const char* pw) {
  char t[sizeof(g_qr.text)];
  strlcpy(t, pw[0] ? "WIFI:T:WPA;S:" : "WIFI:T:nopass;S:", sizeof(t));
  qrAppendEscaped(t, sizeof(t), ssid);
  if (pw[0]) {
    strlcat(t, ";P:", sizeof(t));
    qrAppendEscaped(t, sizeof(t), pw);
  }
  strlcat(t, ";;", sizeof(t));
  if (g_qr.tried && !strcmp(t, g_qr.text)) return;
  strlcpy(g_qr.text, t, sizeof(g_qr.text));
  g_qr.tried = true;
  g_qr.size = 0;
  esp_qrcode_config_t cfg = {};
  cfg.display_func = qrStore;
  cfg.max_qrcode_version = kQrMaxVersion;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, t);  // ~2x107 B heap for a moment, calls qrStore
}

scanner::MeterEntry* g_snap = nullptr;  // metersCapacity() entries, allocated in begin()
size_t g_n = 0;
scanner::ExtrasSnapshot g_xs;

struct PageRef { uint8_t type; uint8_t meter; };
PageRef g_list[PgCount + 1 + 3 * scanner::kMaxMeters];
uint8_t g_list_n = 0;

void buildPages() {
  g_n = scanner::metersSnapshot(g_snap, scanner::metersCapacity());
  g_list_n = 0;
  if (g_setup) {  // first setup: nothing else until a home WLAN is configured
    g_list[g_list_n++] = {kPgSetupLogo, 0};
    g_list[g_list_n++] = {kPgSetup, 0};
    if (g_h > 32) {
      updateQr(g_setup_ssid, g_setup_open ? "" : core::authApPassword());
      if (g_qr.size) g_list[g_list_n++] = {kPgSetupQr, 0};
    }
    if (g_page >= g_list_n) g_page = 0;
    return;
  }
  // Per meter its pages one after the other: reading, consumption, chart.
  // The consumption pages need the daily values of the log (SD or flash).
  const bool hist = storage::mounted();
  const uint8_t per_meter = (1u << PgMeters) | (hist ? (1u << PgConsumption) | (1u << PgChart) : 0);
  bool meters_done = false;
  for (uint8_t t = 0; t < PgCount; ++t) {
    if (!(g_tc.pages & (1u << t))) continue;
    if (per_meter & (1u << t)) {
      if (meters_done) continue;
      meters_done = true;
      for (size_t i = 0; i < g_n; ++i) {
        if (!(g_snap[i].stats.count || g_snap[i].stats.value.has_value)) continue;
        for (uint8_t k : {PgMeters, PgConsumption, PgChart})
          if ((g_tc.pages & per_meter & (1u << k)) && g_list_n < sizeof(g_list) / sizeof(g_list[0]))
            g_list[g_list_n++] = {k, static_cast<uint8_t>(i)};
      }
    } else if (t == PgPower) {
      if (power::available()) g_list[g_list_n++] = {t, 0};
    } else if (t != PgConsumption && t != PgChart) {
      g_list[g_list_n++] = {t, 0};
    }
  }
  if (g_list_n == 0) g_list[g_list_n++] = {PgOverview, 0};  // never an empty display
  if (g_page >= g_list_n) g_page = 0;
}

void fmtAgo(uint32_t ms, char* out, size_t n) {
  const uint32_t s = ms / 1000;
  if (s < 60) snprintf(out, n, "%lu s", static_cast<unsigned long>(s));
  else if (s < 3600) snprintf(out, n, "%lu min", static_cast<unsigned long>(s / 60));
  else if (s < 86400) snprintf(out, n, "%lu h %02lu min", static_cast<unsigned long>(s / 3600), static_cast<unsigned long>((s / 60) % 60));
  else snprintf(out, n, "%lu d %lu h", static_cast<unsigned long>(s / 86400), static_cast<unsigned long>((s / 3600) % 24));
}

// Decimal text with German comma.
void fmtDec(int64_t m, int8_t e, char* out, size_t n) {
  wmbus::formatDecimal(m, e, out, n);
  for (char* p = out; *p; ++p)
    if (*p == '.') *p = ',';
}

void txt(int x, int y, const char* s) { g_oled->drawString(x + g_ox, y + g_oy, s); }

void header(const char* title) {
  g_oled->setFont(ArialMT_Plain_10);
  g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
  txt(0, 0, title);
  if (g_list_n > 1) {
    char b[8];
    snprintf(b, sizeof(b), "%u/%u", g_page + 1, g_list_n);
    g_oled->setTextAlignment(TEXT_ALIGN_RIGHT);
    g_oled->drawString(127 - 2 + g_ox, g_oy, b);
    g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
  }
}

void pageOverview() {
  char line[64], a[32], b[48], ago[24];
  const scanner::RadioStatus rs = scanner::radioStatus();
  uint32_t own = 0, last_ms = 0;
  int16_t rssi = 0;
  for (size_t i = 0; i < g_n; ++i) {
    own += g_snap[i].stats.count;
    if (g_snap[i].stats.count && g_snap[i].stats.last_ms >= last_ms) {
      last_ms = g_snap[i].stats.last_ms;
      rssi = g_snap[i].stats.last_rssi_x2;
    }
  }
  const char* mq = mqtt::stateString();
  const char* tag = !strcmp(mq, "disabled") ? "" : (mqtt::isConnected() ? "  MQTT ok" : "  MQTT --");
  snprintf(line, sizeof(line), "%s  %s%s", rs.profile ? rs.profile->id : "-", scanner::toString(rs.state), tag);
  header(line);
  snprintf(line, sizeof(line), "Eigene RX: %lu (%u Zähler)", static_cast<unsigned long>(own), static_cast<unsigned>(g_n));
  txt(0, 11, line);
  bool show_pw = false;
  net::shortStatus(a, sizeof(a), b, sizeof(b), show_pw);
  if (g_h <= 32) {
    txt(0, 22, a);
    return;
  }
  if (own) {
    fmtAgo(nowMs() - last_ms, ago, sizeof(ago));
    snprintf(line, sizeof(line), "Letzter: vor %s, %d dBm", ago, rssi / 2);
  } else {
    snprintf(line, sizeof(line), "Letzter: -");
  }
  txt(0, 22, line);
  txt(0, 33, a);
  txt(0, 44, b);
  // During the first setup the AP password has its own page (pageSetup).
}

// First WLAN setup: AP name and the generated password, large and with one
// fixed-width cell per character so that neighbouring letters do not run
// together (ArialMT is proportional; the old 10 px line at y=54 was also cut
// off at the bottom edge). The password alphabet has no 0/O/1/l/I.
void pageSetup() {
  header(g_setup_ssid);
  if (g_setup_open) {  // self-built hardware: open setup WLAN
    txt(0, 11, "WLAN ohne Passwort");
    if (g_h <= 32) return;
    txt(0, 24, "Mit Handy oder PC");
    txt(0, 35, "verbinden, dann öffnen:");
    txt(0, 50, g_setup_ip);
    return;
  }
  const char* pw = core::authApPassword();
  const size_t n = strlen(pw);
  const bool tall = g_h > 32;
  if (tall) txt(0, 11, "WLAN-Passwort:");
  // 64 px: two rows of 7 in 16 px font (cells 18 px); 32 px: one row, 10 px font.
  const size_t per_row = tall ? 7 : 14;
  const int cell = tall ? 18 : 9;
  const int y0 = tall ? 24 : 14;
  g_oled->setFont(tall ? ArialMT_Plain_16 : ArialMT_Plain_10);
  g_oled->setTextAlignment(TEXT_ALIGN_CENTER);
  for (size_t i = 0; i < n; ++i) {
    const char c[2] = {pw[i], 0};
    const int x = static_cast<int>(i % per_row) * cell + cell / 2;
    const int y = y0 + static_cast<int>(i / per_row) * 19;
    g_oled->drawString(x + g_ox, y + g_oy, c);
  }
  g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
  g_oled->setFont(ArialMT_Plain_10);
}

void txtCenter(int y, const char* s) {
  g_oled->setTextAlignment(TEXT_ALIGN_CENTER);
  g_oled->drawString(64 + g_ox, y + g_oy, s);
  g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
}

// Boot splash (D39): logo with the name, version below.
void drawSplash() {
  g_oled->drawXbm(0, g_h > 32 ? 8 : 0, kLogoW, kLogoH, kLogoXbm);
  if (g_h <= 32) return;
  g_oled->setFont(ArialMT_Plain_10);
  txtCenter(46, "Version " MS_FW_VERSION);
}

void pageSetupLogo() {
  g_oled->drawXbm(g_ox, g_oy, kLogoW, kLogoH, kLogoXbm);
  if (g_h <= 32) return;
  g_oled->setFont(ArialMT_Plain_10);
  txtCenter(37, "Version " MS_FW_VERSION);
  txtCenter(50, "Ersteinrichtung");
}

// QR code to join the device WLAN, dark modules on a lit square (scanners
// expect a light quiet zone), hint and address of the web UI on the right.
void pageSetupQr() {
  const int n = g_qr.size, px = 2, side = n * px, off = (64 - side) / 2;
  g_oled->setColor(WHITE);
  g_oled->fillRect(0, 0, 64, 64);
  g_oled->setColor(BLACK);
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x)
      if (g_qr.bits[(y * n + x) / 8] & (1u << ((y * n + x) % 8))) g_oled->fillRect(off + x * px, off + y * px, px, px);
  g_oled->setColor(WHITE);
  g_oled->setFont(ArialMT_Plain_10);
  static const char* const kLines[] = {"Mit Kamera", "scannen,", "dann im", "Browser:"};
  for (int i = 0; i < 4; ++i) txt(67, 1 + i * 12, kLines[i]);
  txt(67, 50, g_setup_ip);
}

uint32_t setupDwellMs(uint8_t type) {
  return type == kPgSetupLogo ? 4000 : type == kPgSetupQr ? 12000 : 9000;
}

void pageMeter(uint8_t i) {
  if (i >= g_n) return;
  const scanner::MeterEntry& e = g_snap[i];
  const scanner::MeterStats& s = e.stats;
  char line[64], num[24], a[24];
  header(e.cfg.name[0] ? e.cfg.name : e.cfg.id);
  const int vy = 12;
  if (s.value.has_value) {
    fmtDec(s.value.mantissa, s.value.exp10, num, sizeof(num));
    g_oled->setFont(ArialMT_Plain_24);
    const uint16_t w = g_oled->getStringWidth(num);
    g_oled->setFont(ArialMT_Plain_10);
    const uint16_t uw = g_oled->getStringWidth(s.value.unit);
    const bool big = g_h > 32 && w + uw + 4 <= 128;
    g_oled->setFont(big ? ArialMT_Plain_24 : ArialMT_Plain_16);
    const uint16_t vw = g_oled->getStringWidth(num);
    txt(0, vy, num);
    g_oled->setFont(ArialMT_Plain_10);
    txt(vw + 3, vy + (big ? 11 : 5), s.value.unit);
  } else {
    g_oled->setFont(ArialMT_Plain_16);
    txt(0, vy, s.value.status == 1 ? "verschlüsselt" : "kein Wert");
    g_oled->setFont(ArialMT_Plain_10);
  }
  if (g_h <= 32) return;
  if (s.count) {
    fmtAgo(nowMs() - s.last_ms, a, sizeof(a));
    snprintf(line, sizeof(line), "vor %s · %d dBm", a, s.last_rssi_x2 / 2);
  } else {
    snprintf(line, sizeof(line), "gespeicherter Stand");
  }
  txt(0, 40, line);
  // Fourth line: warning from the meter status, else consumption since the
  // last month end (both values decoded from telegrams of this boot).
  line[0] = 0;
  if (scanner::metersExtras(e.cfg.id, g_xs)) {
    const bool batt = scanner::batteryWarning(g_xs);
    if (batt || (g_xs.has_status && (g_xs.status & 0x18))) {
      snprintf(line, sizeof(line), "%s", batt ? "! Batterie schwach" : "! Störung gemeldet");
    } else {
      const scanner::ExtraSnap& mv = g_xs.v[static_cast<size_t>(wmbus::Extra::MonthValue)];
      const scanner::ExtraSnap& md = g_xs.v[static_cast<size_t>(wmbus::Extra::MonthDate)];
      // month value of the meter itself: compare with its own reading (D67)
      if (mv.present && s.value.has_value && !s.value.restored && mv.exp10 == s.dev_exp10 &&
          !strcmp(mv.unit, s.value.unit)) {
        fmtDec(s.dev_mantissa - mv.mantissa, s.dev_exp10, num, sizeof(num));
        if (md.present && md.date_valid)
          snprintf(line, sizeof(line), "seit %02u.%02u.: %s %s", md.day, md.month, num, s.value.unit);
        else
          snprintf(line, sizeof(line), "seit Monatsende: %s %s", num, s.value.unit);
      }
    }
  }
  if (line[0]) txt(0, 52, line);
}

void pageRadio() {
  char line[64];
  const scanner::RadioStatus rs = scanner::radioStatus();
  auto& c = scanner::counters();
  snprintf(line, sizeof(line), "Funk  %s", rs.profile ? rs.profile->id : "-");
  header(line);
  if (rs.profile)
    snprintf(line, sizeof(line), "%lu,%03lu MHz  %s", static_cast<unsigned long>(rs.profile->frequency_hz / 1000000),
             static_cast<unsigned long>((rs.profile->frequency_hz / 1000) % 1000), scanner::toString(rs.state));
  else
    snprintf(line, sizeof(line), "%s", scanner::toString(rs.state));
  txt(0, 11, line);
  const uint32_t ok = c.crc_ok.load(), bad = c.crc_fail.load();
  if (ok + bad)
    snprintf(line, sizeof(line), "Frames %lu  CRC %lu%%", static_cast<unsigned long>(c.frames_complete.load()),
             static_cast<unsigned long>(100ULL * ok / (ok + bad)));
  else
    snprintf(line, sizeof(line), "Frames %lu", static_cast<unsigned long>(c.frames_complete.load()));
  txt(0, 22, line);
  if (g_h <= 32) return;
  snprintf(line, sizeof(line), "Eigene %lu  Fremde %lu", static_cast<unsigned long>(c.own_frames.load()),
           static_cast<unsigned long>(c.foreign_frames.load()));
  txt(0, 33, line);
  snprintf(line, sizeof(line), "Verluste %lu  Lücken %lu",
           static_cast<unsigned long>(c.fifo_overruns.load() + c.queue_drops.load()), static_cast<unsigned long>(rs.gaps));
  txt(0, 44, line);
}

void pageNetwork() {
  char line[64], a[32], b[48];
  header("Netzwerk");
  bool show_pw = false;
  net::shortStatus(a, sizeof(a), b, sizeof(b), show_pw);
  if (net::staConnected()) {
    snprintf(line, sizeof(line), "%s  %d dBm", WiFi.SSID().c_str(), WiFi.RSSI());
    txt(0, 11, line);
    txt(0, 22, a);
  } else {
    txt(0, 11, a);
    txt(0, 22, b);
  }
  if (g_h <= 32) return;
  const char* mq = mqtt::stateString();
  snprintf(line, sizeof(line), "MQTT: %s",
           !strcmp(mq, "connected") ? "verbunden" : !strcmp(mq, "disabled") ? "aus" : !strcmp(mq, "error") ? "getrennt" : "verbindet");
  txt(0, 33, line);
  snprintf(line, sizeof(line), "Zeit: %s", net::timeSynced() ? "NTP" : "nicht synchron");
  txt(0, 44, line);
}

void pageSystem() {
  char line[64], a[24];
  snprintf(line, sizeof(line), "System  %s", MS_FW_VERSION);
  header(line);
  fmtAgo(nowMs(), a, sizeof(a));
  snprintf(line, sizeof(line), "Laufzeit %s", a);
  txt(0, 11, line);
  snprintf(line, sizeof(line), "Heap %lu KB (min %lu)", static_cast<unsigned long>(ESP.getFreeHeap() / 1024),
           static_cast<unsigned long>(ESP.getMinFreeHeap() / 1024));
  txt(0, 22, line);
  if (g_h <= 32) return;
  struct tm t;
  if (net::localTime(t)) {
    snprintf(line, sizeof(line), "%02d:%02d  %02d.%02d.%04d", t.tm_hour, t.tm_min, t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    txt(0, 33, line);
  }
  const ota_online::Summary up = ota_online::summary();
  if (up.available) {
    snprintf(line, sizeof(line), "Update: %s", up.latest);
    txt(0, 44, line);
  } else {
    txt(0, 44, board::profile().id);
  }
}

// Battery and supply (1.0.0-beta.7): only values the board measures. PMU:
// voltage with two decimals, ADC: one decimal and "ca." (about ±3 %).
// Millivolts as German decimal text with 1 or 2 decimals, rounded.
void fmtMv(uint16_t mv, int dec, char* out, size_t n) {
  const unsigned div = dec == 1 ? 100 : 10, u = (mv + div / 2) / div, base = dec == 1 ? 10 : 100;
  snprintf(out, n, dec == 1 ? "%u,%01u" : "%u,%02u", u / base, u % base);
}

void pagePower() {
  char line[64], v[16];
  const power::Reading r = power::read();
  const bool adc = r.source == power::Source::Adc;
  // ADC: without a battery the charger output is measured, hence "Akkuanschluss".
  if (r.bat_percent >= 0) snprintf(line, sizeof(line), "Akku  %d %%", r.bat_percent);
  else snprintf(line, sizeof(line), "%s", adc ? "Akkuanschluss" : "Akku");
  header(line);
  if (!r.valid) {
    txt(0, 11, r.read_errors ? "Messung fehlgeschlagen" : "Messung läuft ...");
    return;
  }
  const char* st = r.charge == power::Charge::Charging      ? "lädt"
                   : r.charge == power::Charge::Full        ? "voll"
                   : r.charge == power::Charge::Discharging ? "Akkubetrieb"
                   : r.charge == power::Charge::NotCharging ? "lädt nicht"
                                                            : "";
  if (r.bat_present == 0) {
    snprintf(line, sizeof(line), "kein Akku angeschlossen");
  } else if (r.bat_mv) {
    fmtMv(r.bat_mv, adc ? 1 : 2, v, sizeof(v));
    snprintf(line, sizeof(line), "%s%s V  %s", adc ? "ca. " : "", v, st);
  } else {
    snprintf(line, sizeof(line), "-");
  }
  txt(0, 11, line);
  if (r.bat_ma_valid && r.bat_present == 1)
    snprintf(line, sizeof(line), "%s %d mA", r.bat_ma >= 0 ? "Ladestrom" : "Entnahme", r.bat_ma >= 0 ? r.bat_ma : -r.bat_ma);
  else if (adc)
    snprintf(line, sizeof(line), "ohne Akku: Ladespannung");
  else
    line[0] = 0;
  txt(0, 22, line);
  if (g_h <= 32) return;
  if (r.usb_present == 1 && r.usb_mv) {
    fmtMv(r.usb_mv, 2, v, sizeof(v));
    if (r.usb_ma >= 0) snprintf(line, sizeof(line), "USB %s V  %d mA", v, r.usb_ma);
    else snprintf(line, sizeof(line), "USB %s V", v);
  } else if (r.usb_present == 0) {
    snprintf(line, sizeof(line), "USB nicht angeschlossen");
  } else {
    line[0] = 0;
  }
  txt(0, 33, line);
  if (r.temp_c10 != INT16_MIN)
    snprintf(line, sizeof(line), "%s %d °C", power::toString(r.source), (r.temp_c10 + (r.temp_c10 >= 0 ? 5 : -5)) / 10);
  else
    snprintf(line, sizeof(line), "ohne Ladechip, nur Spannung");
  txt(0, 44, line);
}

// ---- consumption pages (0.9.14) -------------------------------------------------------
// From the daily values of the log (storage::readDays: last value per local
// day, today's running aggregate included). Consumption of a period = newest
// reading in the period minus the last reading before it; days without
// reception are not interpolated (their consumption falls on the next day
// with reception, as in the web UI's history).
constexpr size_t kDayRows = 36;  // month to date + the day before + spare
// 0.9.15: the rows (~1.7 KB) live on the heap only while computing (once a
// minute at most): static DRAM is scarce on boards without PSRAM.
storage::DayRow* g_rows = nullptr;

struct Consumption {
  char id[9] = {0};
  uint32_t at = 0;         // computed at (uptime ms), 0 = never
  uint32_t count = 0;      // telegram count of the meter at that time
  bool ok = false;         // daily values read
  bool busy = false;       // log medium busy at the last attempt
  char unit[8] = {0};
  uint8_t dec = 0;
  // NAN = no reading in the period
  double today = NAN, yesterday = NAN, week = NAN, month = NAN;
  double day[7];           // last 7 days, oldest first, NAN = no reading
  uint8_t day_wd[7];       // weekday 0 = Monday
  bool today_partial = true;
};
Consumption g_cons;

// Days since 1970-01-01 for a proleptic Gregorian date (H. Hinnant).
int32_t daysFromCivil(int32_t y, uint32_t m, uint32_t d) {
  y -= m <= 2;
  const int32_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
  const uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}
int32_t dayNumber(uint32_t yyyymmdd) {
  return daysFromCivil(static_cast<int32_t>(yyyymmdd / 10000), (yyyymmdd / 100) % 100, yyyymmdd % 100);
}

// Reading at the end of `end` (inclusive) minus the reading before `start`.
double periodConsumption(const storage::DayRow* r, int n, int32_t start, int32_t end) {
  double base = NAN, last = NAN;
  bool in_period = false;
  for (int i = 0; i < n; ++i) {
    if (!r[i].has_value) continue;
    const int32_t dn = dayNumber(r[i].date);
    if (dn < start) base = r[i].last;
    else if (dn <= end) {
      if (isnan(base) && !in_period) base = r[i].first;  // no earlier reading: start of the first day
      last = r[i].last;
      in_period = true;
    }
  }
  if (!in_period || isnan(base)) return NAN;
  const double v = last - base;
  return v < 0 && v > -1e-9 ? 0 : v;
}

void loadConsumption(const scanner::MeterEntry& e, uint32_t now) {
  Consumption& c = g_cons;
  const bool same = !strcmp(c.id, e.point.id);
  if (same && c.at && c.count == e.stats.count && now - c.at < 60000) return;
  std::unique_ptr<storage::DayRow[]> rows(new (std::nothrow) storage::DayRow[kDayRows]);
  g_rows = rows.get();
  const int n = g_rows ? storage::readDays(e.point.id, g_rows, kDayRows, 50) : -1;
  if (n < 0) {  // busy or not mounted: keep the last result of this meter
    if (!same) {
      c = Consumption{};
      strlcpy(c.id, e.point.id, sizeof(c.id));
    }
    c.busy = true;
    c.at = now;
    return;
  }
  c = Consumption{};
  strlcpy(c.id, e.point.id, sizeof(c.id));
  c.at = now ? now : 1;
  c.count = e.stats.count;
  c.ok = true;
  for (int i = 0; i < n; ++i) {
    if (g_rows[i].unit[0]) strlcpy(c.unit, g_rows[i].unit, sizeof(c.unit));
    if (g_rows[i].decimals > c.dec) c.dec = g_rows[i].decimals;
  }
  // Today: local date if synced, else the running aggregate's date.
  uint32_t today = 0;
  struct tm t;
  if (net::localTime(t)) today = static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
  for (int i = 0; i < n && !today; ++i)
    if (g_rows[i].today) today = g_rows[i].date;
  if (!today && n) today = g_rows[n - 1].date;
  if (!today) return;
  const int32_t td = dayNumber(today);
  const int32_t monday = td - (td + 3) % 7;  // 1970-01-01 was a Thursday
  const int32_t first = dayNumber(today / 100 * 100 + 1);
  c.today = periodConsumption(g_rows, n, td, td);
  c.yesterday = periodConsumption(g_rows, n, td - 1, td - 1);
  c.week = periodConsumption(g_rows, n, monday, td);
  c.month = periodConsumption(g_rows, n, first, td);
  for (int k = 0; k < 7; ++k) {
    const int32_t d = td - 6 + k;
    c.day[k] = periodConsumption(g_rows, n, d, d);
    c.day_wd[k] = static_cast<uint8_t>((d + 3) % 7);
  }
}

bool isCubicMetres(const char* u) { return !strcmp(u, "m³") || !strcmp(u, "m3"); }

// Consumption text: water in litres up to 10 m³, else the meter's unit.
void fmtCons(double v, const Consumption& c, bool litres, char* out, size_t n) {
  if (isnan(v)) {
    snprintf(out, n, "-");
    return;
  }
  if (litres) snprintf(out, n, "%.0f l", v * 1000.0);
  else snprintf(out, n, "%.*f %s", c.dec > 3 ? 3 : c.dec, v, isCubicMetres(c.unit) ? "m³" : c.unit);
  for (char* p = out; *p; ++p)
    if (*p == '.') *p = ',';
}

// Shorten s (in place, UTF-8 safe) until it fits into `w` pixels.
void fitText(char* s, int w) {
  size_t len = strlen(s);
  while (len > 1 && g_oled->getStringWidth(s) > w) {
    do { --len; } while (len > 0 && (static_cast<uint8_t>(s[len]) & 0xC0) == 0x80);
    s[len] = 0;
  }
}

void meterHeader(const scanner::MeterEntry& e, const char* suffix) {
  char t[48];
  snprintf(t, sizeof(t), "%s%s", e.cfg.name[0] ? e.cfg.name : e.cfg.id, suffix);
  g_oled->setFont(ArialMT_Plain_10);
  fitText(t, g_list_n > 1 ? 100 : 127);
  header(t);
}

void pageConsumption(uint8_t i) {
  if (i >= g_n) return;
  const scanner::MeterEntry& e = g_snap[i];
  loadConsumption(e, nowMs());
  const Consumption& c = g_cons;
  meterHeader(e, "");
  if (!c.ok) {
    txt(0, 14, c.busy ? "Aufzeichnung belegt ..." : "Noch keine Tageswerte");
    return;
  }
  const double vals[4] = {c.today, c.yesterday, c.week, c.month};
  bool litres = isCubicMetres(c.unit);
  for (double v : vals)
    if (!isnan(v) && fabs(v) >= 10.0) litres = false;
  static const char* const lbl[4] = {"Heute", "Gestern", "Woche", "Monat"};
  char v[24];
  auto row = [&](uint8_t j, int y, bool big) {
    g_oled->setFont(ArialMT_Plain_10);
    txt(0, y + (big ? 4 : 0), lbl[j]);
    fmtCons(vals[j], c, litres, v, sizeof(v));
    g_oled->setFont(big ? ArialMT_Plain_16 : ArialMT_Plain_10);
    g_oled->setTextAlignment(TEXT_ALIGN_RIGHT);
    g_oled->drawString(126 + g_ox, y + g_oy, v);
    g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
    g_oled->setFont(ArialMT_Plain_10);
  };
  if (g_h > 32) {  // today large, then yesterday, week (since Monday), month
    row(0, 11, true);
    row(1, 31, false);
    row(2, 42, false);
    row(3, 53, false);
  } else {
    row(0, 11, false);
    row(3, 21, false);
  }
}

void pageChart(uint8_t i) {
  if (i >= g_n) return;
  const scanner::MeterEntry& e = g_snap[i];
  loadConsumption(e, nowMs());
  const Consumption& c = g_cons;
  meterHeader(e, " · 7 Tage");
  if (!c.ok) {
    txt(0, 14, c.busy ? "Aufzeichnung belegt ..." : "Noch keine Tageswerte");
    return;
  }
  double mx = 0, sum = 0;
  int full = 0;
  bool litres = isCubicMetres(c.unit);
  for (int k = 0; k < 7; ++k) {
    if (isnan(c.day[k])) continue;
    if (c.day[k] > mx) mx = c.day[k];
    if (fabs(c.day[k]) >= 10.0) litres = false;
    if (k < 6) {
      sum += c.day[k];
      full++;
    }
  }
  const bool tall = g_h > 32;
  char a[24], b[32];
  int top = 12, bottom = g_h - 1;
  if (tall) {
    fmtCons(c.today, c, litres, a, sizeof(a));
    snprintf(b, sizeof(b), "Heute %s", a);
    txt(0, 11, b);
    if (full) {
      fmtCons(sum / full, c, litres, a, sizeof(a));
      snprintf(b, sizeof(b), "Ø %s", a);
      g_oled->setTextAlignment(TEXT_ALIGN_RIGHT);
      g_oled->drawString(126 + g_ox, 11 + g_oy, b);
      g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
    }
    top = 25;
    bottom = 51;
  }
  static const char* const wd[7] = {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
  const int h = bottom - top;
  g_oled->drawHorizontalLine(g_ox, bottom + g_oy, 127);
  for (int k = 0; k < 7; ++k) {
    const int x = 1 + k * 18;
    const double v = c.day[k];
    if (!isnan(v) && mx > 0) {
      int bh = static_cast<int>(lround(h * (v > 0 ? v : 0) / mx));
      if (v > 0 && bh < 1) bh = 1;
      if (k == 6) g_oled->drawRect(x + g_ox, bottom - bh + g_oy, 14, bh + 1);  // today: provisional
      else g_oled->fillRect(x + g_ox, bottom - bh + g_oy, 14, bh + 1);
    } else if (isnan(v)) {
      g_oled->drawHorizontalLine(x + 5 + g_ox, bottom - 2 + g_oy, 4);  // no reception that day
    }
    if (tall) {
      g_oled->setTextAlignment(TEXT_ALIGN_CENTER);
      g_oled->drawString(x + 7 + g_ox, 52 + g_oy, wd[c.day_wd[k]]);
      g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
    }
  }
}

void drawTest() {
  g_oled->clear();
  g_oled->drawRect(0, 0, 128, g_h);
  g_oled->setFont(ArialMT_Plain_16);
  g_oled->setTextAlignment(TEXT_ALIGN_CENTER);
  g_oled->drawString(64, g_h / 2 - 9, "wMBusScope");
  g_oled->setFont(ArialMT_Plain_10);
  g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
  for (int x = 4; x < 124; x += 8) g_oled->fillRect(x, 3, 4, 4);
}

// Firmware update running (D58): progress instead of the pages.
void drawUpdate() {
  g_oled->setFont(ArialMT_Plain_16);
  g_oled->setTextAlignment(TEXT_ALIGN_CENTER);
  g_oled->drawString(64, 0, "Update");
  g_oled->setFont(ArialMT_Plain_10);
  const int pc = ota::percent();
  if (ota::restarting()) {
    g_oled->drawString(64, 22, "fertig, Neustart");
  } else {
    char line[24];
    if (pc >= 0) snprintf(line, sizeof(line), "%d %%", pc);
    else snprintf(line, sizeof(line), "wird empfangen");
    g_oled->drawString(64, 22, line);
    g_oled->drawRect(4, 38, 120, 8);
    if (pc > 0) g_oled->fillRect(6, 40, 116 * pc / 100, 4);
  }
  if (g_h > 48) g_oled->drawString(64, 50, "Funkempfang pausiert");
  g_oled->setTextAlignment(TEXT_ALIGN_LEFT);
}

void draw() {
  g_oled->clear();
  if (ota::busy() || ota::restarting()) {
    drawUpdate();
    g_oled->display();
    return;
  }
  if (nowMs() < g_test_until) {
    drawTest();
    g_oled->display();
    return;
  }
  if (static_cast<int32_t>(g_splash_until - nowMs()) > 0) {
    drawSplash();
    g_oled->display();
    return;
  }
  // Burn-in protection: move everything by up to 1 px, changing every minute.
  const uint32_t minute = nowMs() / 60000;
  g_ox = g_tc.shift ? static_cast<int>(minute % 2) : 0;
  g_oy = g_tc.shift ? static_cast<int>((minute / 2) % 2) : 0;
  const PageRef& p = g_list[g_page];
  switch (p.type) {
    case PgMeters: pageMeter(p.meter); break;
    case PgConsumption: pageConsumption(p.meter); break;
    case PgChart: pageChart(p.meter); break;
    case PgRadio: pageRadio(); break;
    case PgNetwork: pageNetwork(); break;
    case PgSystem: pageSystem(); break;
    case PgPower: pagePower(); break;
    case kPgSetup: pageSetup(); break;
    case kPgSetupLogo: pageSetupLogo(); break;
    case kPgSetupQr: pageSetupQr(); break;
    default: pageOverview(); break;
  }
  g_oled->display();
}

void releaseDisplay() {
  if (g_oled) {
    g_oled->displayOff();
    delete g_oled;
    g_oled = nullptr;
  }
  Wire.end();
  g_present = false;
}

void setupButton() {
  if (g_btn_pin >= 0) pinMode(g_btn_pin, INPUT);  // release the old pin's pull
  g_btn_pin = -1;
  if (g_tc.btn < 0 || pinProblem(g_tc.btn, false)) return;
  g_btn_pin = g_tc.btn;
  const bool input_only = !core::gpioHasPull(g_btn_pin);
  pinMode(g_btn_pin, input_only || g_tc.btn_pull == 0 ? INPUT : (g_tc.btn_pull == 1 ? INPUT_PULLUP : INPUT_PULLDOWN));
  g_btn_last = false;
  g_btn_long_fired = false;
}

void applyHardware() {
  releaseDisplay();
  g_hwt = effectiveHw(g_tc);
  g_h = g_hwt.geometry == 1 ? 32 : 64;
  if (!g_tc.enabled || !g_hwt.usable) return;
  pulseReset(g_hwt.rst);
  const uint8_t addr = probeAddr(g_hwt);
  if (!addr) return;
  const OLEDDISPLAY_GEOMETRY geo = g_hwt.geometry == 1 ? GEOMETRY_128_32 : GEOMETRY_128_64;
  if (g_hwt.driver == 1)
    g_oled = new SH1106Wire(addr, g_hwt.sda, g_hwt.scl, geo, I2C_ONE, g_hwt.hz);
  else
    g_oled = new SSD1306Wire(addr, g_hwt.sda, g_hwt.scl, geo, I2C_ONE, g_hwt.hz);
  if (!g_oled || !g_oled->init()) {
    releaseDisplay();
    return;
  }
  if (g_tc.flip) g_oled->flipScreenVertically();
  if (g_tc.invert) g_oled->invertDisplay();
  g_oled->setContrast(g_tc.contrast);
  g_contrast_applied = g_tc.contrast;
  g_present = true;
  g_on = true;
  g_hwt.addr = addr;
}

void wake(uint32_t now) {
  g_manual_off = false;
  g_awake_until = now + static_cast<uint32_t>(g_tc.timeout_s) * 1000;
}

void nextPage(int dir, uint32_t now) {
  if (g_list_n == 0) return;
  g_page = static_cast<uint8_t>((g_page + g_list_n + dir) % g_list_n);
  g_page_since = now;
  g_pause_rotate_until = now + 30000;  // manual paging pauses auto-rotation
}

bool nightNow() {
  if (!g_tc.night || g_tc.night_from == g_tc.night_to) return false;
  struct tm t;
  if (!net::localTime(t)) return false;  // no time: no night mode
  const uint16_t m = static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min);
  return g_tc.night_from < g_tc.night_to ? (m >= g_tc.night_from && m < g_tc.night_to)
                                          : (m >= g_tc.night_from || m < g_tc.night_to);
}

void runScan() {
  int8_t sda, scl;
  {
    Lock l;
    if (!g_scan.pending) return;
    g_scan.pending = false;
    g_scan.running = true;
    sda = g_scan.sda;
    scl = g_scan.scl;
  }
  releaseDisplay();
  uint8_t found[16];
  uint8_t n = 0;
  Wire.begin(sda, scl, 100000);
  Wire.setTimeOut(10);
  for (uint8_t a = 0x08; a < 0x78 && n < sizeof(found); ++a) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) found[n++] = a;
  }
  Wire.end();
  {
    Lock l;
    memcpy(g_scan.found, found, n);
    g_scan.n = n;
    g_scan.running = false;
    g_scan.done = true;
  }
  g_tc_gen = 0;  // re-initialise the display with the configured pins
}

void pollButton(uint32_t now) {
  if (g_btn_pin < 0) return;
  const bool level = digitalRead(g_btn_pin) == HIGH;
  const bool pressed = g_tc.btn_active_low ? !level : level;
  if (pressed != g_btn_last) {
    if (now - g_btn_change < 30) return;  // debounce
    g_btn_change = now;
    g_btn_last = pressed;
    if (pressed) {
      g_btn_down_at = now;
      g_btn_long_fired = false;
    } else if (!g_btn_long_fired) {  // short press
      {
        Lock l;
        g_st.button_presses++;
      }
      const bool visible = g_on && !g_manual_off;
      if (!visible || g_tc.power != static_cast<uint8_t>(Power::AlwaysOn)) wake(now);
      if (visible) nextPage(1, now);
    }
  } else if (pressed && !g_btn_long_fired && now - g_btn_down_at >= 1500) {
    g_btn_long_fired = true;  // long press: switch off / on
    if (g_on && !g_manual_off) {
      g_manual_off = true;
      g_awake_until = 0;
    } else {
      wake(now);
    }
  }
}

void displayTask(void*) {
  uint32_t last_sec = 0;
  bool booted = false;
  for (;;) {
    const uint32_t now = nowMs();
    uint32_t gen;
    {
      Lock l;
      gen = g_cfg_gen;
      if (gen != g_tc_gen) g_tc = g_cfg;
    }
    if (gen != g_tc_gen) {
      const bool first = !booted;
      booted = true;
      g_tc_gen = gen;
      applyHardware();
      setupButton();
      if (first || g_tc.power != static_cast<uint8_t>(Power::AlwaysOn)) wake(now);
      if (first && g_present) g_splash_until = now + kSplashMs;
      if (g_hw) {
        g_hw->oled_present = g_present;
        g_hw->oled_addr = g_present ? g_hwt.addr : 0;
        g_hw->oled_probed = true;
      }
      g_last_draw = 0;
    }
    runScan();
    // Battery readings: the PMU shares this task's I2C bus (board/power.h).
    power::poll(now, g_present ? g_hwt.sda : -1, g_present ? g_hwt.scl : -1);
    switch (g_req_action) {
      case 1: wake(now); nextPage(1, now); break;
      case 2: wake(now); nextPage(-1, now); break;
      case 3: wake(now); break;
      case 4: g_manual_off = true; g_awake_until = 0; break;
      case 5: wake(now); g_test_until = now + 3000; break;
      default: break;
    }
    if (g_req_action) {
      g_req_action = 0;
      g_last_draw = 0;
    }
    pollButton(now);

    if (now - last_sec >= 500) {
      last_sec = now;
      bool open = false;
      const bool setup = net::setupInfo(g_setup_ssid, sizeof(g_setup_ssid), g_setup_ip, sizeof(g_setup_ip), open);
      g_setup_open = open;
      if (setup != g_setup) {  // entering or leaving the first setup: start at the first page
        g_setup = setup;
        g_page = 0;
        g_page_since = now;
        g_last_draw = 0;
      }
      // Own telegram received: wake (Timeout mode) and show that meter.
      g_n = scanner::metersSnapshot(g_snap, scanner::metersCapacity());
      uint32_t own = 0;
      int newest = -1;
      uint32_t newest_ms = 0;
      for (size_t i = 0; i < g_n; ++i) {
        own += g_snap[i].stats.count;
        if (g_snap[i].stats.count && g_snap[i].stats.last_ms >= newest_ms) {
          newest_ms = g_snap[i].stats.last_ms;
          newest = static_cast<int>(i);
        }
      }
      if (own != g_own_seen) {
        const bool first = g_own_seen == 0 && own > 1;
        g_own_seen = own;
        if (!first && g_tc.wake_on_telegram && g_tc.power == static_cast<uint8_t>(Power::Timeout)) {
          wake(now);
          buildPages();
          for (uint8_t k = 0; k < g_list_n; ++k)
            if (g_list[k].type == PgMeters && g_list[k].meter == newest) {
              g_page = k;
              g_page_since = now;
            }
        }
      }
    }

    // Desired visibility.
    // First setup: always on and bright (only a long button press switches off).
    const bool night = !g_setup && nightNow();
    bool want = g_tc.enabled && g_present && !g_manual_off;
    const bool updating = ota::busy() || ota::restarting();
    if (updating) wake(now);
    if (want && !g_setup && g_tc.power != static_cast<uint8_t>(Power::AlwaysOn)) want = static_cast<int32_t>(g_awake_until - now) > 0;
    const bool woken = static_cast<int32_t>(g_awake_until - now) > 0;
    if (want && night && !g_tc.night_dim && !woken) want = false;  // night: off unless woken
    if (g_present && want != g_on) {
      if (want) g_oled->displayOn(); else g_oled->displayOff();
      g_on = want;
      g_last_draw = 0;
    }
    if (g_present && g_on) {
      const uint8_t contrast = (night && g_tc.night_dim && !woken) ? 1 : g_tc.contrast;
      if (contrast != g_contrast_applied) {
        g_oled->setContrast(contrast);
        g_contrast_applied = contrast;
      }
      const bool splash = static_cast<int32_t>(g_splash_until - now) > 0;
      if (splash) g_page_since = now;  // the first page gets its full time after the logo
      const uint32_t dwell = g_setup ? setupDwellMs(g_list[g_page < g_list_n ? g_page : 0].type)
                                     : static_cast<uint32_t>(g_tc.page_s) * 1000;
      if ((g_tc.rotate || g_setup) && !splash && g_list_n > 1 && now - g_page_since >= dwell &&
          static_cast<int32_t>(now - g_pause_rotate_until) >= 0) {
        g_page = static_cast<uint8_t>((g_page + 1) % g_list_n);
        g_page_since = now;
        g_last_draw = 0;
      }
      if (g_last_draw == 0 || now - g_last_draw >= 1000 || (g_splash_until && !splash)) {
        if (!splash) g_splash_until = 0;
        buildPages();
        draw();
        g_last_draw = now ? now : 1;
      }
    }
    {
      Lock l;
      g_st.state = !g_tc.enabled ? "disabled" : !g_hwt.usable ? "no_hardware" : !g_present ? "not_found" : g_on ? "on" : "off";
      g_st.present = g_present;
      g_st.addr = g_present ? g_hwt.addr : 0;
      g_st.sda = g_hwt.sda;
      g_st.scl = g_hwt.scl;
      g_st.rst = g_hwt.rst;
      g_st.driver = g_hwt.driver;
      g_st.geometry = g_hwt.geometry;
      g_st.page = g_page;
      g_st.page_count = g_list_n;
      const PageRef& p = g_list[g_page < g_list_n ? g_page : 0];
      if ((p.type == PgMeters || p.type == PgConsumption || p.type == PgChart) && p.meter < g_n)
        snprintf(g_st.page_name, sizeof(g_st.page_name), "%s:%s",
                 p.type == PgMeters ? "meter" : kPageKeys[p.type], g_snap[p.meter].cfg.id);
      else
        strlcpy(g_st.page_name,
                p.type == kPgSetup       ? "setup"
                : p.type == kPgSetupLogo ? "setup_logo"
                : p.type == kPgSetupQr   ? "setup_qr"
                                         : kPageKeys[p.type < PgCount ? p.type : 0],
                sizeof(g_st.page_name));
      g_st.awake_remaining_ms = static_cast<int32_t>(g_awake_until - now) > 0 ? g_awake_until - now : 0;
      g_st.night_active = night;
      g_st.button_pressed = g_btn_last;
    }
    vTaskDelay(pdMS_TO_TICKS(25));
  }
}

// ---- configuration parsing ----------------------------------------------------------------
bool parseHm(const char* s, uint16_t& out) {
  if (!s || strlen(s) != 5 || s[2] != ':') return false;
  const int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');
  if (s[0] < '0' || s[0] > '2' || h > 23 || m > 59 || s[3] < '0' || s[3] > '5') return false;
  out = static_cast<uint16_t>(h * 60 + m);
  return true;
}

int8_t pinArg(JsonVariantConst v, int8_t keep) {
  if (v.isNull()) return keep;
  return static_cast<int8_t>(v.as<int>() < 0 ? -1 : v.as<int>());
}

Result fail(const char* code, const char* msg) { return {code, msg}; }

}  // namespace

// ---- public ------------------------------------------------------------------------------

void probe(core::HwDiag& d) {
  if (!g_mux) g_mux = xSemaphoreCreateMutex();
  g_hw = &d;
  Config c;
  loadConfig(c);
  {
    Lock l;
    g_cfg = c;
  }
  const Hw h = effectiveHw(c);
  d.oled_probed = true;
  if (!c.enabled || !h.usable) return;
  pulseReset(h.rst);
  const uint8_t a = probeAddr(h);
  d.oled_present = a != 0;
  d.oled_addr = a;
}

bool usesPin(int pin) {
  if (pin < 0 || !g_mux) return false;
  Config c;
  {
    Lock l;
    c = g_cfg;
  }
  if (!c.enabled && c.btn != pin) return false;
  const Hw h = effectiveHw(c);
  return pin == h.sda || pin == h.scl || pin == h.rst || pin == c.btn;
}

bool begin() {
  if (!g_mux) g_mux = xSemaphoreCreateMutex();
  if (!g_snap) g_snap = scanner::metersSnapshotBuffer();
  if (!g_snap) return false;
  return xTaskCreatePinnedToCore(displayTask, "oled", 4096, nullptr, 1, nullptr, 0) == pdPASS;
}

const char* stateString() {
  Lock l;
  return g_st.state;  // static string literal
}

void fillStatus(JsonObject o, bool with_gpio) {
  Config c;
  Status s;
  {
    Lock l;
    c = g_cfg;
    s = g_st;
  }
  char b[8];
  o["state"] = s.state;
  JsonObject hw = o["hardware"].to<JsonObject>();
  hw["present"] = s.present;
  if (s.present) {
    snprintf(b, sizeof(b), "0x%02X", s.addr);
    hw["i2c_addr"] = b;
  }
  hw["driver"] = s.driver == 1 ? "sh1106" : "ssd1306";
  hw["geometry"] = s.geometry == 1 ? "128x32" : "128x64";
  hw["sda"] = s.sda;
  hw["scl"] = s.scl;
  hw["rst"] = s.rst;
  const auto& p = board::profile();
  hw["board_has_display"] = p.i2c_sda >= 0;
  hw["board_sda"] = p.i2c_sda;
  hw["board_scl"] = p.i2c_scl;
  JsonObject pg = o["page"].to<JsonObject>();
  pg["index"] = s.page;
  pg["count"] = s.page_count;
  pg["name"] = s.page_name;
  o["awake_remaining_s"] = s.awake_remaining_ms / 1000;
  o["night_active"] = s.night_active;
  JsonObject bt = o["button"].to<JsonObject>();
  bt["pressed"] = s.button_pressed;
  bt["presses"] = s.button_presses;

  JsonObject k = o["config"].to<JsonObject>();
  k["enabled"] = c.enabled;
  k["hardware"] = c.custom_hw ? "custom" : "board";
  k["driver"] = c.driver == 1 ? "sh1106" : "ssd1306";
  k["geometry"] = c.geometry == 1 ? "128x32" : "128x64";
  k["sda"] = c.sda;
  k["scl"] = c.scl;
  k["rst"] = c.rst;
  if (c.addr) {
    snprintf(b, sizeof(b), "0x%02X", c.addr);
    k["i2c_addr"] = b;
  } else {
    k["i2c_addr"] = "auto";
  }
  k["i2c_hz"] = c.i2c_hz;
  k["rotate_180"] = c.flip;
  k["invert"] = c.invert;
  k["contrast"] = c.contrast;
  JsonArray pages = k["pages"].to<JsonArray>();
  for (uint8_t t = 0; t < PgCount; ++t)
    if (c.pages & (1u << t)) pages.add(kPageKeys[t]);
  k["page_seconds"] = c.page_s;
  k["auto_rotate"] = c.rotate;
  k["power"] = kPowerKeys[c.power < 3 ? c.power : 0];
  k["timeout_s"] = c.timeout_s;
  k["wake_on_telegram"] = c.wake_on_telegram;
  k["night"] = c.night;
  char hm[8];
  snprintf(hm, sizeof(hm), "%02u:%02u", c.night_from / 60, c.night_from % 60);
  k["night_from"] = hm;
  snprintf(hm, sizeof(hm), "%02u:%02u", c.night_to / 60, c.night_to % 60);
  k["night_to"] = hm;
  k["night_action"] = c.night_dim ? "dim" : "off";
  k["pixel_shift"] = c.shift;
  k["button_gpio"] = c.btn;
  k["button_active_low"] = c.btn_active_low;
  k["button_pull"] = c.btn_pull == 0 ? "none" : c.btn_pull == 1 ? "up" : "down";

  // GPIO overview for the UI (usable pins with reason / warning).
  if (!with_gpio) return;
  JsonArray g = o["gpio"].to<JsonArray>();
  for (int pin = 0; pin <= core::gpioMax(); ++pin) {
    const char* e_in = pinProblem(pin, false);
    if (e_in && strstr(e_in, "existiert")) continue;
    JsonObject x = g.add<JsonObject>();
    x["gpio"] = pin;
    const char* e_out = pinProblem(pin, true);
    x["input"] = e_in == nullptr;
    x["output"] = e_out == nullptr;
    if (e_in) x["reason"] = e_in;
    else if (e_out) x["reason"] = e_out;
    x["pull"] = core::gpioHasPull(pin);
    if (const char* w = pinWarning(pin)) x["warning"] = w;
  }
}

Result applyConfig(JsonObjectConst in) {
  Config c;
  {
    Lock l;
    c = g_cfg;
  }
  if (in["enabled"].is<bool>()) c.enabled = in["enabled"];
  if (in["hardware"].is<const char*>()) {
    const char* h = in["hardware"];
    if (!strcmp(h, "custom")) c.custom_hw = true;
    else if (!strcmp(h, "board")) c.custom_hw = false;
    else return fail("invalid_argument", "hardware: board oder custom");
  }
  if (in["driver"].is<const char*>()) {
    const char* d = in["driver"];
    if (!strcmp(d, "ssd1306")) c.driver = 0;
    else if (!strcmp(d, "sh1106")) c.driver = 1;
    else return fail("invalid_argument", "driver: ssd1306 oder sh1106");
  }
  if (in["geometry"].is<const char*>()) {
    const char* g = in["geometry"];
    if (!strcmp(g, "128x64")) c.geometry = 0;
    else if (!strcmp(g, "128x32")) c.geometry = 1;
    else return fail("invalid_argument", "geometry: 128x64 oder 128x32");
  }
  c.sda = pinArg(in["sda"], c.sda);
  c.scl = pinArg(in["scl"], c.scl);
  c.rst = pinArg(in["rst"], c.rst);
  if (in["i2c_addr"].is<const char*>()) {
    const char* a = in["i2c_addr"];
    if (!strcmp(a, "auto")) c.addr = 0;
    else {
      const long v = strtol(a, nullptr, 0);
      if (v < 0x08 || v > 0x77) return fail("invalid_argument", "i2c_addr: auto oder 0x08–0x77");
      c.addr = static_cast<uint8_t>(v);
    }
  }
  if (!in["i2c_hz"].isNull()) {
    const uint32_t hz = in["i2c_hz"].as<uint32_t>();
    if (hz != 100000 && hz != 400000) return fail("invalid_argument", "i2c_hz: 100000 oder 400000");
    c.i2c_hz = hz;
  }
  if (in["rotate_180"].is<bool>()) c.flip = in["rotate_180"];
  if (in["invert"].is<bool>()) c.invert = in["invert"];
  if (!in["contrast"].isNull()) {
    const int v = in["contrast"].as<int>();
    if (v < 1 || v > 255) return fail("invalid_argument", "contrast: 1–255");
    c.contrast = static_cast<uint8_t>(v);
  }
  if (in["pages"].is<JsonArrayConst>()) {
    uint8_t m = 0;
    for (JsonVariantConst v : in["pages"].as<JsonArrayConst>()) {
      bool known = false;
      for (uint8_t t = 0; t < PgCount; ++t)
        if (v.is<const char*>() && !strcmp(v.as<const char*>(), kPageKeys[t])) {
          m |= 1u << t;
          known = true;
        }
      if (!known) return fail("invalid_argument", "pages: overview, meters, consumption, chart, radio, network, system");
    }
    if (!m) return fail("invalid_argument", "mindestens eine Seite auswählen");
    c.pages = m;
  }
  if (!in["page_seconds"].isNull()) {
    const int v = in["page_seconds"].as<int>();
    if (v < 2 || v > 120) return fail("invalid_argument", "page_seconds: 2–120");
    c.page_s = static_cast<uint8_t>(v);
  }
  if (in["auto_rotate"].is<bool>()) c.rotate = in["auto_rotate"];
  if (in["power"].is<const char*>()) {
    bool ok = false;
    for (uint8_t i = 0; i < 3; ++i)
      if (!strcmp(in["power"].as<const char*>(), kPowerKeys[i])) {
        c.power = i;
        ok = true;
      }
    if (!ok) return fail("invalid_argument", "power: always_on, timeout oder on_demand");
  }
  if (!in["timeout_s"].isNull()) {
    const int v = in["timeout_s"].as<int>();
    if (v < 5 || v > 3600) return fail("invalid_argument", "timeout_s: 5–3600");
    c.timeout_s = static_cast<uint16_t>(v);
  }
  if (in["wake_on_telegram"].is<bool>()) c.wake_on_telegram = in["wake_on_telegram"];
  if (in["night"].is<bool>()) c.night = in["night"];
  if (in["night_from"].is<const char*>() && !parseHm(in["night_from"], c.night_from))
    return fail("invalid_argument", "night_from: HH:MM");
  if (in["night_to"].is<const char*>() && !parseHm(in["night_to"], c.night_to))
    return fail("invalid_argument", "night_to: HH:MM");
  if (in["night_action"].is<const char*>()) {
    const char* a = in["night_action"];
    if (!strcmp(a, "dim")) c.night_dim = true;
    else if (!strcmp(a, "off")) c.night_dim = false;
    else return fail("invalid_argument", "night_action: dim oder off");
  }
  if (in["pixel_shift"].is<bool>()) c.shift = in["pixel_shift"];
  c.btn = pinArg(in["button_gpio"], c.btn);
  if (in["button_active_low"].is<bool>()) c.btn_active_low = in["button_active_low"];
  if (in["button_pull"].is<const char*>()) {
    const char* p = in["button_pull"];
    if (!strcmp(p, "none")) c.btn_pull = 0;
    else if (!strcmp(p, "up")) c.btn_pull = 1;
    else if (!strcmp(p, "down")) c.btn_pull = 2;
    else return fail("invalid_argument", "button_pull: none, up oder down");
  }

  // Pin checks.
  static char msg[112];
  if (c.custom_hw) {
    if (c.sda < 0 || c.scl < 0) return fail("invalid_argument", "Eigene Hardware: SDA und SCL angeben");
    const struct { int8_t pin; const char* name; } outs[] = {{c.sda, "SDA"}, {c.scl, "SCL"}, {c.rst, "RST"}};
    for (const auto& x : outs) {
      if (const char* e = pinProblem(x.pin, true)) {
        snprintf(msg, sizeof(msg), "%s (GPIO %d): %s", x.name, x.pin, e);
        return fail("invalid_argument", msg);
      }
    }
    if (c.sda == c.scl || (c.rst >= 0 && (c.rst == c.sda || c.rst == c.scl)))
      return fail("invalid_argument", "SDA, SCL und RST müssen verschiedene GPIOs sein");
  }
  if (c.btn >= 0) {
    if (const char* e = pinProblem(c.btn, false)) {
      snprintf(msg, sizeof(msg), "Taste (GPIO %d): %s", c.btn, e);
      return fail("invalid_argument", msg);
    }
    const Hw h = effectiveHw(c);
    if (c.btn == h.sda || c.btn == h.scl || c.btn == h.rst)
      return fail("invalid_argument", "Taste: GPIO wird bereits vom Display verwendet");
    if (!core::gpioHasPull(c.btn) && c.btn_pull != 0)
      return fail("invalid_argument", "Dieser GPIO hat keinen internen Pull-Widerstand: Pull auf „keiner“ stellen und extern beschalten");
  }
  if (!saveConfig(c)) return fail("storage_error", "Speichern im Flash fehlgeschlagen");
  Lock l;
  g_cfg = c;
  g_cfg_gen++;
  return {};
}

Result action(const char* a) {
  static const char* const names[] = {"", "next", "prev", "wake", "off", "test"};
  for (uint8_t i = 1; i < 6; ++i)
    if (a && !strcmp(a, names[i])) {
      g_req_action = i;
      return {};
    }
  return fail("invalid_argument", "action: next, prev, wake, off oder test");
}

uint32_t startScan(JsonObjectConst in, Result& r) {
  Config c;
  {
    Lock l;
    c = g_cfg;
    if (g_scan.pending || g_scan.running) {
      r = fail("busy", "I2C-Suche läuft bereits");
      return 0;
    }
  }
  const Hw h = effectiveHw(c);
  const int8_t sda = pinArg(in["sda"], h.sda), scl = pinArg(in["scl"], h.scl);
  static char msg[96];
  if (sda < 0 || scl < 0 || sda == scl) {
    r = fail("invalid_argument", "SDA und SCL angeben");
    return 0;
  }
  for (int8_t pin : {sda, scl})
    if (const char* e = pinProblem(pin, true)) {
      snprintf(msg, sizeof(msg), "GPIO %d: %s", pin, e);
      r = fail("invalid_argument", msg);
      return 0;
    }
  if (c.btn >= 0 && (sda == c.btn || scl == c.btn)) {
    r = fail("invalid_argument", "GPIO ist als Taste eingestellt");
    return 0;
  }
  Lock l;
  g_scan = ScanJob{};
  g_scan.id = ++g_next_job;
  g_scan.pending = true;
  g_scan.sda = sda;
  g_scan.scl = scl;
  return g_scan.id;
}

bool fillScanJob(uint32_t id, JsonObject o) {
  Lock l;
  if (id == 0 || id != g_scan.id) return false;
  o["id"] = id;
  o["type"] = "display_i2c_scan";
  o["state"] = g_scan.done ? "done" : "running";
  if (g_scan.done) {
    JsonObject res = o["result"].to<JsonObject>();
    res["sda"] = g_scan.sda;
    res["scl"] = g_scan.scl;
    JsonArray a = res["addresses"].to<JsonArray>();
    char b[6];
    for (uint8_t i = 0; i < g_scan.n; ++i) {
      snprintf(b, sizeof(b), "0x%02X", g_scan.found[i]);
      a.add(b);
    }
  }
  return true;
}

}  // namespace display
