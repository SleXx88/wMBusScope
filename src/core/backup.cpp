#include "backup.h"
#include "fw_version.h"

#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <ctype.h>
#include <memory>
#include <new>
#include <stdarg.h>
#include <string.h>
#include <time.h>

#include "api/serial_api.h"
#include "app_context.h"
#include "board/custom_hw.h"
#include "board/status_led.h"
#include "board_profile.h"
#include "core/backup_crypto.h"
#include "core/lazy_mutex.h"
#include "core/ota.h"
#include "core/ota_online.h"
#include "costs/costs.h"
#include "display/oled.h"
#include "mail/mail_service.h"
#include "modbus/modbus_server.h"
#include "mqtt/mqtt_service.h"
#include "network/net_manager.h"
#include "radio/driver.h"
#include "radio/radio_profiles.h"
#include "scanner/discovery.h"
#include "scanner/meters.h"
#include "scanner/radio_settings.h"
#include "scanner/radio_task.h"
#include "storage/sd_log.h"
#include "wmbus_crypto.h"

namespace backup {
namespace {

constexpr uint32_t kJobBase = 5000000;           // distinct from the other job id ranges
constexpr size_t kRamMax = 32 * 1024;             // backups without history are a few KB
constexpr size_t kMaxUpload = 8UL * 1024 * 1024;  // with history: about 60 bytes per day and meter
constexpr size_t kMaxLine = 8 * 1024;
constexpr size_t kChunk = 1024;
constexpr size_t kOutBuf = 2048;
constexpr size_t kDaysPerLine = 40;
constexpr uint32_t kKeepMs = 30UL * 60UL * 1000UL;  // export result and upload are kept for 30 min
constexpr const char* kDir = "/meterscope/backup";
constexpr const char* kExportPath = "/meterscope/backup/export.bin";
constexpr const char* kUploadPath = "/meterscope/backup/upload.bin";
constexpr const char* kFormat = "wmbusscope-backup";

// Areas a restore can select; lines of the file map to one of them.
enum Sec : uint16_t {
  kMeters = 1, kCosts = 2, kNetwork = 4, kMqtt = 8, kMail = 16,
  kDisplay = 32, kRadio = 64, kSystem = 128, kHardware = 256, kHistory = 512, kModbus = 1024,
};
struct SecName { Sec bit; const char* name; };
const SecName kSecNames[] = {{kMeters, "meters"}, {kCosts, "costs"},     {kNetwork, "network"}, {kMqtt, "mqtt"},
                             {kMail, "mail"},     {kDisplay, "display"}, {kRadio, "radio"},     {kSystem, "system"},
                             {kHardware, "hardware"}, {kHistory, "history"}, {kModbus, "modbus"}};
constexpr uint16_t kAllSecs = 2047;

uint16_t secOfLine(const char* s) {
  struct M { const char* s; Sec b; };
  static const M m[] = {{"meters", kMeters}, {"currency", kCosts}, {"tariff", kCosts},    {"network", kNetwork},
                        {"mqtt", kMqtt},     {"mail", kMail},      {"display", kDisplay}, {"led", kDisplay},
                        {"radio", kRadio},   {"discovery", kRadio}, {"storage", kSystem}, {"update", kSystem},
                        {"hardware", kHardware}, {"day", kHistory}, {"modbus", kModbus}};
  for (const auto& x : m)
    if (!strcmp(x.s, s)) return x.b;
  return 0;
}
const char* secName(uint16_t bit) {
  for (const auto& x : kSecNames)
    if (x.bit == bit) return x.name;
  return "?";
}

// Keys of the display/LED settings that belong to the hardware (pins, chip).
const char* const kDisplayHwKeys[] = {"hardware", "driver", "geometry", "sda", "scl", "rst", "i2c_addr", "i2c_hz",
                                      "button_gpio", "button_active_low", "button_pull"};
const char* const kLedHwKeys[] = {"gpio", "active_low"};
template <size_t N>
bool isKey(const char* const (&keys)[N], const char* k) {
  for (const char* x : keys)
    if (!strcmp(x, k)) return true;
  return false;
}

// ---- state (g_mux) -------------------------------------------------------------------
SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(core::lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

enum class Kind : uint8_t { Export, Inspect, Restore };
struct Job {
  uint32_t id = 0;
  Kind kind = Kind::Export;
  uint8_t phase = 0;  // 0 none, 1 queued, 2 running, 3 done
  uint8_t percent = 0;
  const char* code = nullptr;
  char message[160] = {0};
  JsonDocument* result = nullptr;
  // parameters
  char pass[kMaxPassphrase + 1] = {0};
  bool history = false;
  uint16_t sections = kAllSecs;
};
Job g_job;
uint32_t g_job_seq = 0;

struct Blob {  // a backup file: on the log medium or in RAM
  bool present = false;
  bool in_file = false;
  std::shared_ptr<uint8_t> ram;
  size_t size = 0;
  uint32_t at_ms = 0;
  bool encrypted = false;
};
Blob g_export;            // last finished export
uint32_t g_export_job = 0;
char g_export_name[96] = {0};
Blob g_upload;             // uploaded file (ready)
const void* g_up_owner = nullptr;  // upload in progress
size_t g_up_cap = 0;
fs::File g_up_file;
bool g_up_failed = false;
bool g_cleaned = false;    // leftovers of an earlier boot removed

std::shared_ptr<uint8_t> makeBuf(size_t n) {
  uint8_t* p = static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_8BIT));
  if (!p) return nullptr;
  return std::shared_ptr<uint8_t>(p, [n](uint8_t* b) {
    wmbus::secureZero(b, n);
    free(b);
  });
}

void deviceSuffix(char out[5]) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(out, 5, "%02x%02x", mac[4], mac[5]);
}

bool ensureDir() {
  fs::FS& f = storage::fs();
  if (!f.exists("/meterscope")) f.mkdir("/meterscope");
  return f.exists(kDir) || f.mkdir(kDir);
}

// SD: the only FatFs file slot may be in use by the logger or a download.
fs::File openRetry(const char* path, const char* mode) {
  for (int i = 0; i < 40; ++i) {
    if (!storage::mounted()) break;
    fs::File f = storage::fs().open(path, mode);
    if (f) return f;
    if (!strcmp(mode, "r") && !storage::fs().exists(path)) break;
    vTaskDelay(pdMS_TO_TICKS(25));
  }
  return fs::File();
}

void removeFile(const char* path) {
  if (storage::mounted() && storage::fs().exists(path)) storage::fs().remove(path);
}

void setJobError(const char* code, const char* msg) {
  Lock l;
  g_job.code = code;
  strlcpy(g_job.message, msg ? msg : code, sizeof(g_job.message));
}

void setPercent(size_t done, size_t total) {
  const uint8_t p = total ? static_cast<uint8_t>(done * 100 / total) : 0;
  Lock l;
  g_job.percent = p > 99 ? 99 : p;
}

// ---- writing (export) ------------------------------------------------------------------
struct Sink {
  bool in_file = false;
  // RAM target: grows in steps up to kRamMax. A classic ESP32 without PSRAM
  // often has no free 32 KB block, while a backup without history has a few KB.
  uint8_t* mem = nullptr;
  size_t cap = 0;
  size_t total = 0;
  uint8_t out[kOutBuf];
  size_t used = 0;
  Cipher* cipher = nullptr;
  const char* error = nullptr;

  bool flush() {
    if (error || used == 0) return !error;
    if (in_file) {
      fs::File f = openRetry(kExportPath, "a");
      if (!f) {
        error = "Datei auf dem Speichermedium nicht beschreibbar";
        return false;
      }
      const size_t w = f.write(out, used);
      f.close();
      if (w != used) {
        error = "Schreibfehler auf dem Speichermedium (voll?)";
        return false;
      }
    } else {
      if (total + used > cap && !grow(total + used)) return false;
      memcpy(mem + total, out, used);
    }
    total += used;
    used = 0;
    return true;
  }
  bool raw(const uint8_t* d, size_t n) {
    while (n && !error) {
      const size_t k = n < kOutBuf - used ? n : kOutBuf - used;
      memcpy(out + used, d, k);
      used += k;
      d += k;
      n -= k;
      if (used == kOutBuf) flush();
    }
    return !error;
  }
  bool data(const uint8_t* d, size_t n) {
    while (n && !error) {
      const size_t k = n < kOutBuf - used ? n : kOutBuf - used;
      memcpy(out + used, d, k);
      if (cipher) cipher->update(out + used, k);
      used += k;
      d += k;
      n -= k;
      if (used == kOutBuf) flush();
    }
    return !error;
  }
  bool grow(size_t need) {
    if (need > kRamMax) {
      error = "Sicherung zu groß für den Arbeitsspeicher (ohne SD-Karte/Flash-Speicher)";
      return false;
    }
    size_t n = cap ? cap : 4096;
    while (n < need) n *= 2;
    if (n > kRamMax) n = kRamMax;
    // plain: no secrets in it; encrypted: only ciphertext reaches this buffer
    uint8_t* p = static_cast<uint8_t*>(heap_caps_realloc(mem, n, MALLOC_CAP_8BIT));
    if (!p) {
      error = "zu wenig Arbeitsspeicher";
      return false;
    }
    mem = p;
    cap = n;
    return true;
  }
  // Hands the RAM buffer over (to the download).
  std::shared_ptr<uint8_t> release() {
    uint8_t* p = mem;
    const size_t n = cap;
    mem = nullptr;
    cap = 0;
    if (!p) return nullptr;
    return std::shared_ptr<uint8_t>(p, [n](uint8_t* b) {
      wmbus::secureZero(b, n);
      free(b);
    });
  }
  ~Sink() {
    wmbus::secureZero(out, sizeof(out));
    if (mem) {
      wmbus::secureZero(mem, cap);
      free(mem);
    }
  }
};

struct Writer {
  Sink sink;
  char* line = nullptr;
  uint32_t lines = 0;
  bool emit(JsonDocument& d) {
    if (sink.error) return false;
    if (d.overflowed()) {
      sink.error = "zu wenig Arbeitsspeicher";
      return false;
    }
    const size_t n = measureJson(d);
    if (n + 2 > kMaxLine) {
      sink.error = "Eintrag zu lang";
      return false;
    }
    serializeJson(d, line, kMaxLine);
    line[n] = '\n';
    sink.data(reinterpret_cast<const uint8_t*>(line), n + 1);
    wmbus::secureZero(line, n + 1);
    d.clear();
    ++lines;
    return !sink.error;
  }
};

// Measuring point of an own meter (D67): only if there is more than the
// defaults (changes, references, offset, key other than the meter id).
bool exportPoint(const scanner::MeterEntry& e, JsonObject m) {
  const scanner::PointRam& r = e.point;
  if (!r.n_changes && !r.n_refs && !r.offset_u && !strcmp(r.id, e.cfg.id)) return false;
  std::unique_ptr<scanner::PointDetail> dp(new (std::nothrow) scanner::PointDetail);  // only while exporting
  if (!dp || !scanner::metersPointDetail(e.cfg.id, *dp)) return false;
  const scanner::PointDetail& d = *dp;
  char b[32], t[12];
  auto date = [&](uint32_t v) -> const char* {
    snprintf(t, sizeof(t), "%04lu-%02lu-%02lu", static_cast<unsigned long>(v / 10000),
             static_cast<unsigned long>(v / 100 % 100), static_cast<unsigned long>(v % 100));
    return t;
  };
  JsonObject p = m["point"].to<JsonObject>();
  p["id"] = static_cast<const char*>(d.ram.id);
  scanner::formatMicro(d.ram.offset_u, b, sizeof(b));
  p["offset"] = b;
  if (d.ram.prev_id[0]) {
    p["prev_id"] = static_cast<const char*>(d.ram.prev_id);
    scanner::formatMicro(d.ram.prev_offset_u, b, sizeof(b));
    p["prev_offset"] = b;
  }
  JsonArray ch = p["changes"].to<JsonArray>();
  for (size_t k = 0; k < d.ram.n_changes; ++k) {
    const scanner::MeterChange& c = d.changes[k];
    JsonObject x = ch.add<JsonObject>();
    x["date"] = date(c.date);
    if (c.applied) x["applied"] = date(c.applied);
    x["old_id"] = static_cast<const char*>(c.old_id);
    x["new_id"] = static_cast<const char*>(c.new_id);
    scanner::formatMicro(c.old_end_u, b, sizeof(b));
    x["old_end"] = b;
    scanner::formatMicro(c.new_start_u, b, sizeof(b));
    x["new_start"] = b;
    scanner::formatMicro(c.offset_before_u, b, sizeof(b));
    x["offset_before"] = b;
  }
  JsonArray rf = p["references"].to<JsonArray>();
  for (size_t k = 0; k < d.ram.n_refs; ++k) {
    JsonObject x = rf.add<JsonObject>();
    x["date"] = date(d.refs[k].date);
    x["meter_id"] = static_cast<const char*>(d.refs[k].meter_id);
    scanner::formatMicro(d.refs[k].value_u, b, sizeof(b));
    x["value"] = b;
  }
  return true;
}

void fillSource(JsonObject o) {
  const board::Profile& p = board::profile();
  o["board"] = p.id;
  o["board_name"] = p.name;
  o["build"] = ota::boardId();
  o["radio"] = radio::boardDriver().info().family;
#ifdef MS_BOARD_CUSTOM
  o["custom"] = true;
#else
  o["custom"] = false;
#endif
  char suf[5];
  deviceSuffix(suf);
  o["device"] = suf;
  char host[40];
  net::hostname(host, sizeof(host));
  o["hostname"] = host;
}

void splitConfig(JsonObjectConst cfg, JsonObject general, JsonObject hw, bool led) {
  for (JsonPairConst kv : cfg) {
    const bool is_hw = led ? isKey(kLedHwKeys, kv.key().c_str()) : isKey(kDisplayHwKeys, kv.key().c_str());
    (is_hw ? hw : general)[kv.key()].set(kv.value());
  }
}

void runExport(JsonObject res) {
  char pass[kMaxPassphrase + 1];
  bool history;
  {
    Lock l;
    strlcpy(pass, g_job.pass, sizeof(pass));
    wmbus::secureZero(g_job.pass, sizeof(g_job.pass));
    history = g_job.history;
  }
  const bool secrets = pass[0] != 0;
  JsonArray warn = res["warnings"].to<JsonArray>();
  if (history && !storage::mounted()) {
    warn.add("Verbrauchshistorie nicht gesichert: kein Speichermedium (SD-Karte oder Flash-Speicher) eingebunden");
    history = false;
  }

  Writer w;
  w.line = static_cast<char*>(malloc(kMaxLine));
  if (!w.line) {
    setJobError("low_memory", "zu wenig Arbeitsspeicher für die Sicherung");
    return;
  }
  // Target: RAM without history (a few KB, grows as needed), else the log medium.
  if (history) {
    if (!storage::mounted() || !ensureDir()) {
      free(w.line);
      setJobError("io_error", "Ordner für die Sicherung auf dem Speichermedium nicht anlegbar");
      return;
    }
    removeFile(kExportPath);
    w.sink.in_file = true;
  }
  Cipher cipher;
  if (secrets) {
    uint8_t hdr[kHeaderLen];
    const uint32_t t0 = millis();
    if (!cipher.beginEncrypt(pass, hdr)) {
      wmbus::secureZero(pass, sizeof(pass));
      free(w.line);
      setJobError("invalid_argument", "Passphrase: 8 bis 64 druckbare Zeichen");
      return;
    }
    res["kdf_ms"] = millis() - t0;
    w.sink.cipher = &cipher;
    w.sink.raw(hdr, sizeof(hdr));
  }
  wmbus::secureZero(pass, sizeof(pass));
  setPercent(5, 100);

  JsonDocument d;
  // header
  d["s"] = "header";
  d["format"] = kFormat;
  d["schema"] = kSchema;
  d["firmware"] = MS_FW_VERSION;
  if (net::timeSynced()) {
    const time_t now = time(nullptr);
    struct tm g;
    gmtime_r(&now, &g);
    char ts[24];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &g);
    d["created_utc"] = ts;
  } else {
    d["created_utc"] = nullptr;
  }
  d["secrets"] = secrets;
  d["history"] = history;
  fillSource(d["source"].to<JsonObject>());
  w.emit(d);

  // own meters (+ AES keys only in the encrypted backup)
  scanner::MeterEntry* snap = new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()];
  size_t nm = snap ? scanner::metersSnapshot(snap, scanner::metersCapacity()) : 0;
  // tariffs and daily values belong to the measuring point (D67)
  char ids[scanner::kMaxMeters][9];
  for (size_t i = 0; i < nm; ++i) strlcpy(ids[i], snap[i].point.id, sizeof(ids[i]));
  uint32_t keys = 0, points = 0;
  bool any_key = false;
  d["s"] = "meters";
  JsonArray ma = d["v"].to<JsonArray>();
  for (size_t i = 0; i < nm; ++i) {
    // Another line before the length limit of the format is reached: a meter
    // with all its changes and readings (D67) takes about 2 KB.
    if (measureJson(d) > kMaxLine - 3 * 1024) {
      w.emit(d);  // clears d
      d["s"] = "meters";
      ma = d["v"].to<JsonArray>();
    }
    JsonObject m = ma.add<JsonObject>();
    m["id"] = snap[i].cfg.id;
    m["manufacturer"] = snap[i].cfg.manufacturer;
    m["name"] = snap[i].cfg.name;
    if (exportPoint(snap[i], m)) ++points;
    any_key = any_key || snap[i].stats.key_set;
    uint8_t key[16];
    if (secrets && snap[i].stats.key_set && scanner::metersKeyById(snap[i].cfg.id, key)) {
      char hex[33];
      for (int k = 0; k < 16; ++k) snprintf(hex + 2 * k, 3, "%02X", key[k]);
      m["key"] = static_cast<const char*>(hex);
      wmbus::secureZero(hex, sizeof(hex));
      ++keys;
    }
    wmbus::secureZero(key, sizeof(key));
  }
  delete[] snap;
  w.emit(d);
  res["meters"] = nm;
  res["keys"] = keys;
  res["points"] = points;
  if (!secrets)
    warn.add(any_key ? "AES-Schlüssel und Passwörter (WLAN, MQTT, E-Mail) sind nicht enthalten: dafür eine verschlüsselte Sicherung mit Passphrase erstellen"
                     : "Passwörter (WLAN, MQTT, E-Mail) sind nicht enthalten: dafür eine verschlüsselte Sicherung mit Passphrase erstellen");

  // tariffs and billing periods
  char cur[4];
  costs::exportCurrency(cur);
  d["s"] = "currency";
  d["v"] = static_cast<const char*>(cur);
  w.emit(d);
  uint32_t tariffs = 0;
  for (size_t i = 0; i < nm; ++i) {
    d["s"] = "tariff";
    d["id"] = static_cast<const char*>(ids[i]);
    if (costs::exportMeter(ids[i], d["v"].to<JsonObject>())) {
      w.emit(d);
      ++tariffs;
    } else {
      d.clear();
    }
  }
  res["tariffs"] = tariffs;

  // radio
  const scanner::RadioSettings rs = scanner::loadRadioSettings();
  d["s"] = "radio";
  d["v"]["profile"] = rs.profile->id;
  d["v"]["autostart"] = rs.autostart;
  w.emit(d);
  d["s"] = "discovery";
  d["v"]["mode"] = scanner::discoveryContinuous() ? "continuous" : "off";  // a timed search is not saved (D69)
  w.emit(d);
  setPercent(15, 100);

  // display and LED: general part here, pins in "hardware"
  JsonDocument hw;
  hw["s"] = "hardware";
  hw["board"] = board::profile().id;
  JsonObject hwv = hw["v"].to<JsonObject>();
  {
    JsonDocument t;
    display::fillStatus(t.to<JsonObject>(), false);
    d["s"] = "display";
    splitConfig(t["config"].as<JsonObjectConst>(), d["v"].to<JsonObject>(), hwv["display"].to<JsonObject>(), false);
    w.emit(d);
  }
  {
    JsonDocument t;
    led::fillStatus(t.to<JsonObject>());
    d["s"] = "led";
    splitConfig(t["config"].as<JsonObjectConst>(), d["v"].to<JsonObject>(), hwv["led"].to<JsonObject>(), true);
    w.emit(d);
  }
  // system: logging and update settings
  d["s"] = "storage";
  storage::fillSettings(d["v"].to<JsonObject>());
  w.emit(d);
  {
    JsonDocument t;
    ota_online::fill(t.to<JsonObject>());
    d["s"] = "update";
    d["v"].set(t["settings"]);
    w.emit(d);
  }
  // MQTT and e-mail (passwords only encrypted)
  d["s"] = "mqtt";
  mqtt::fillBackup(d["v"].to<JsonObject>(), secrets);
  w.emit(d);
  d["s"] = "mail";
  mail::fillBackup(d["v"].to<JsonObject>(), secrets);
  w.emit(d);
  d["s"] = "modbus";  // D68
  modbus::fillBackup(d["v"].to<JsonObject>());
  w.emit(d);
  // hardware-specific settings
#ifdef MS_BOARD_CUSTOM
  board::customFillBackup(hwv["custom"].to<JsonObject>());
#endif
  w.emit(hw);
  // network last among the settings (restored last as well)
  d["s"] = "network";
  net::fillBackup(d["v"].to<JsonObject>(), secrets);
  w.emit(d);
  setPercent(25, 100);

  // daily history of the own meters (optional)
  uint32_t days = 0, hist_meters = 0;
  if (history) {
    char* chunk = static_cast<char*>(malloc(kChunk));
    if (!chunk) {
      warn.add("Verbrauchshistorie nicht gesichert: zu wenig Arbeitsspeicher");
    } else {
      for (size_t i = 0; i < nm && !w.sink.error; ++i) {
        uint32_t off = 0;
        uint32_t in_line = 0, mdays = 0;
        bool failed = false;
        d["s"] = "day";
        d["id"] = static_cast<const char*>(ids[i]);
        JsonArray rows = d["v"].to<JsonArray>();
        for (;;) {
          int n = -1;
          for (int tries = 0; tries < 20 && n < 0; ++tries) {
            n = storage::dayExportChunk(ids[i], off, chunk, kChunk);
            if (n < 0) vTaskDelay(pdMS_TO_TICKS(50));
          }
          if (n < 0) {
            failed = true;
            break;
          }
          if (n == 0) break;
          for (char* p = chunk; *p;) {
            char* nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char* cr = strchr(p, '\r');
            if (cr) *cr = 0;
            if (strlen(p) >= 10 && p[4] == '-' && p[7] == '-') {  // day line (not the CSV header)
              rows.add(static_cast<const char*>(p));
              ++mdays;
              if (++in_line == kDaysPerLine) {
                w.emit(d);
                d["s"] = "day";
                d["id"] = static_cast<const char*>(ids[i]);
                rows = d["v"].to<JsonArray>();
                in_line = 0;
              }
            }
            if (!nl) break;
            p = nl + 1;
          }
        }
        if (in_line) w.emit(d);
        else d.clear();
        if (failed) {
          char m[96];
          snprintf(m, sizeof(m), "Verbrauchshistorie von %s unvollständig: Speichermedium belegt", ids[i]);
          warn.add(static_cast<const char*>(m));
        }
        if (mdays) ++hist_meters;
        days += mdays;
        setPercent(25 + (i + 1) * 70 / (nm ? nm : 1), 100);
      }
      free(chunk);
    }
  }
  res["history_meters"] = hist_meters;
  res["history_days"] = days;

  d["s"] = "end";
  d["lines"] = w.lines;
  w.emit(d);
  if (secrets) {
    uint8_t tag[kTagLen];
    cipher.finish(tag);
    w.sink.raw(tag, sizeof(tag));
  }
  w.sink.flush();
  free(w.line);
  if (w.sink.error) {
    if (w.sink.in_file) removeFile(kExportPath);
    setJobError(w.sink.in_file ? "io_error" : "too_large", w.sink.error);
    return;
  }

  // file name: wmbusscope-backup-<hostname>-<YYYYMMDD-HHMM>.jsonl[.enc]
  char host[40], stamp[20] = "";
  net::hostname(host, sizeof(host));
  struct tm lt;
  if (net::localTime(lt)) strftime(stamp, sizeof(stamp), "-%Y%m%d-%H%M", &lt);
  char name[96];
  snprintf(name, sizeof(name), "wmbusscope-backup-%s%s.jsonl%s", host, stamp, secrets ? ".enc" : "");
  res["filename"] = static_cast<const char*>(name);
  res["size"] = w.sink.total;
  res["encrypted"] = secrets;
  res["history"] = history;
  res["medium"] = w.sink.in_file ? storage::medium() : "ram";
  Lock l;
  g_export = Blob{};
  g_export.present = true;
  g_export.in_file = w.sink.in_file;
  g_export.ram = w.sink.release();
  g_export.size = w.sink.total;
  g_export.at_ms = millis();
  g_export.encrypted = secrets;
  g_export_job = g_job.id;
  strlcpy(g_export_name, name, sizeof(g_export_name));
}

// ---- reading (inspect, restore) ---------------------------------------------------------
struct Source {
  Blob b;
  int read(size_t off, uint8_t* buf, size_t n) {
    if (off >= b.size) return 0;
    if (n > b.size - off) n = b.size - off;
    if (!b.in_file) {
      memcpy(buf, b.ram.get() + off, n);
      return static_cast<int>(n);
    }
    fs::File f = openRetry(kUploadPath, "r");
    if (!f) return -1;
    int got = -1;
    if (f.seek(off)) got = static_cast<int>(f.read(buf, n));
    f.close();
    return got == static_cast<int>(n) ? got : -1;
  }
};

struct Ctx;
using LineFn = bool (*)(Ctx& c, char* line, size_t len);

struct Ctx {
  Source src;
  Cipher cipher;
  bool encrypted = false;
  char* line = nullptr;
  uint8_t* chunk = nullptr;
  JsonObject res;
  JsonArray warn;
  const char* code = nullptr;
  char msg[160] = {0};
  uint32_t lineno = 0;
  // pass 1
  bool header = false, ended = false;
  uint16_t present = 0;
  JsonDocument hdr;  // header line
  // pass 2
  uint16_t want = 0;
  // own meters before the restore, struck out (id "") when a line names them
  bool own_loaded = false;
  size_t n_own = 0;
  char own[scanner::kMaxMeters][9];
  bool restart_required = false;
  JsonDocument net;  // network line, applied at the end
  char imp_id[9] = {0};
  uint32_t imp_lines = 0;

  bool fail(const char* c, const char* fmt, ...) __attribute__((format(printf, 3, 4))) {
    code = c;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    return false;
  }
};

// One pass over all lines. Encrypted: decrypts and checks the tag at the end.
bool runPass(Ctx& c, LineFn fn, size_t pct_from, size_t pct_to) {
  size_t start = 0, end = c.src.b.size;
  if (c.encrypted) {
    if (end < kHeaderLen + kTagLen) return c.fail("bad_file", "Datei zu kurz");
    start = kHeaderLen;
    end -= kTagLen;
    if (!c.cipher.rewind()) return c.fail("bad_file", "Entschlüsselung nicht möglich");
  }
  size_t llen = 0;
  c.lineno = 0;
  for (size_t off = start; off < end;) {
    const size_t n = end - off < kChunk ? end - off : kChunk;
    if (c.src.read(off, c.chunk, n) != static_cast<int>(n)) return c.fail("io_error", "Sicherungsdatei nicht lesbar");
    if (c.encrypted) c.cipher.update(c.chunk, n);
    for (size_t i = 0; i < n; ++i) {
      const char ch = static_cast<char>(c.chunk[i]);
      if (ch == '\n') {
        c.line[llen] = 0;
        ++c.lineno;
        if (llen && !fn(c, c.line, llen)) return false;
        wmbus::secureZero(c.line, llen);
        llen = 0;
      } else if (ch != '\r') {
        if (llen + 1 >= kMaxLine) return c.fail("bad_file", "Zeile %lu zu lang", static_cast<unsigned long>(c.lineno + 1));
        c.line[llen++] = ch;
      }
    }
    wmbus::secureZero(c.chunk, n);
    off += n;
    setPercent(pct_from + (off - start) * (pct_to - pct_from) / (end - start ? end - start : 1), 100);
  }
  if (llen) {
    c.line[llen] = 0;
    ++c.lineno;
    if (!fn(c, c.line, llen)) return false;
    wmbus::secureZero(c.line, llen);
  }
  if (c.encrypted) {
    uint8_t tag[kTagLen];
    if (c.src.read(end, tag, kTagLen) != static_cast<int>(kTagLen)) return c.fail("io_error", "Sicherungsdatei nicht lesbar");
    if (!c.cipher.verify(tag)) return c.fail("wrong_passphrase", "Passphrase falsch oder Datei beschädigt");
  }
  return true;
}

// Encrypted: checks only the tag over the whole file, so a wrong passphrase is
// reported as such and not as an unreadable first line.
bool verifyTag(Ctx& c) {
  if (c.src.b.size < kHeaderLen + kTagLen) return c.fail("bad_file", "Datei zu kurz");
  const size_t start = kHeaderLen, end = c.src.b.size - kTagLen;
  if (!c.cipher.rewind()) return c.fail("bad_file", "Entschlüsselung nicht möglich");
  for (size_t off = start; off < end;) {
    const size_t n = end - off < kChunk ? end - off : kChunk;
    if (c.src.read(off, c.chunk, n) != static_cast<int>(n)) return c.fail("io_error", "Sicherungsdatei nicht lesbar");
    c.cipher.update(c.chunk, n);
    wmbus::secureZero(c.chunk, n);
    off += n;
  }
  uint8_t tag[kTagLen];
  if (c.src.read(end, tag, kTagLen) != static_cast<int>(kTagLen)) return c.fail("io_error", "Sicherungsdatei nicht lesbar");
  if (!c.cipher.verify(tag)) return c.fail("wrong_passphrase", "Passphrase falsch oder Datei beschädigt");
  return true;
}

// ---- pass 1: check the file, summary ------------------------------------------------------
JsonObject secObj(Ctx& c, uint16_t bit) {
  JsonObject s = c.res["sections"][secName(bit)];
  if (s.isNull()) {
    s = c.res["sections"][secName(bit)].to<JsonObject>();
    s["present"] = true;
  }
  return s;
}

bool checkLine(Ctx& c, char* line, size_t len) {
  JsonDocument d;
  if (deserializeJson(d, line, len) != DeserializationError::Ok || !d.is<JsonObject>())
    return c.fail("bad_file", "Zeile %lu ist kein gültiger Eintrag", static_cast<unsigned long>(c.lineno));
  const char* s = d["s"] | "";
  if (!c.header) {
    if (strcmp(s, "header") != 0 || strcmp(d["format"] | "", kFormat) != 0)
      return c.fail("bad_file", "keine wMBusScope-Sicherung");
    const int schema = d["schema"] | 0;
    if (schema < 1) return c.fail("bad_file", "keine wMBusScope-Sicherung");
    if (schema > kSchema)
      return c.fail("not_supported", "Sicherung einer neueren Firmware (Format %d): bitte zuerst die Firmware aktualisieren", schema);
    c.header = true;
    c.hdr.set(d);
    return true;
  }
  if (c.ended) return c.fail("bad_file", "Daten nach dem Ende der Sicherung");
  if (!strcmp(s, "end")) {
    if ((d["lines"] | 0u) != c.lineno - 1) return c.fail("bad_file", "Sicherung unvollständig");
    c.ended = true;
    return true;
  }
  const uint16_t bit = secOfLine(s);
  if (!bit) return true;  // unknown line of a later minor version: ignored
  c.present |= bit;
  JsonObject sec = secObj(c, bit);
  JsonObjectConst v = d["v"];
  if (!strcmp(s, "meters")) {
    uint32_t n = 0, k = 0;
    // may be spread over several lines (D72)
    JsonArray list = sec["list"].is<JsonArray>() ? sec["list"].as<JsonArray>() : sec["list"].to<JsonArray>();
    for (JsonObjectConst m : d["v"].as<JsonArrayConst>()) {
      JsonObject x = list.add<JsonObject>();
      x["id"] = m["id"];
      x["name"] = m["name"];
      x["key"] = !m["key"].isNull();
      if (!m["point"].isNull()) {  // measuring point with meter changes / reference readings (D67)
        x["point_id"] = m["point"]["id"];
        x["changes"] = m["point"]["changes"].size();
        x["references"] = m["point"]["references"].size();
      }
      ++n;
      if (!m["key"].isNull()) ++k;
    }
    sec["count"] = (sec["count"] | 0u) + n;
    sec["keys"] = (sec["keys"] | 0u) + k;
    sec["capacity"] = scanner::metersCapacity();  // of this device
  } else if (!strcmp(s, "currency")) {
    sec["currency"] = d["v"];
  } else if (!strcmp(s, "tariff")) {
    sec["tariffs"] = (sec["tariffs"] | 0) + 1;
  } else if (!strcmp(s, "network")) {
    sec["ssid"] = v["sta"]["ssid"];
    sec["sta_enabled"] = v["sta"]["enabled"];
    sec["dhcp"] = v["sta"]["dhcp"] | true;
    if (!(v["sta"]["dhcp"] | true)) sec["static_ip"] = v["sta"]["ip"];
    sec["password"] = !v["sta"]["password"].isNull();
    sec["password_missing"] = (v["sta"]["password_set"] | false) && v["sta"]["password"].isNull();
    sec["hostname"] = v["hostname"];
  } else if (!strcmp(s, "modbus")) {
    sec["enabled"] = v["enabled"];
    sec["port"] = v["port"];
    sec["slots"] = v["slots"].size();
  } else if (!strcmp(s, "mqtt") || !strcmp(s, "mail")) {
    sec["enabled"] = v["enabled"];
    sec["host"] = v["host"];
    sec["password"] = !v["password"].isNull();
    sec["password_missing"] = (v["password_set"] | false) && v["password"].isNull();
  } else if (!strcmp(s, "radio")) {
    const char* id = v["profile"] | "";
    const radio::ProfileParams* p = radio::findProfile(id);
    sec["profile"] = id;
    sec["supported"] = p && p->implemented && radio::boardDriver().supports(*p);
  } else if (!strcmp(s, "hardware")) {
    sec["board"] = d["board"];
  } else if (!strcmp(s, "day")) {
    const char* id = d["id"] | "";
    JsonArray ms = sec["meters"].is<JsonArray>() ? sec["meters"].as<JsonArray>() : sec["meters"].to<JsonArray>();
    bool known = false;
    for (JsonVariantConst x : ms) known = known || !strcmp(x | "", id);
    if (!known) ms.add(id);
    sec["days"] = (sec["days"] | 0u) + d["v"].size();
  }
  return true;
}

// ---- pass 2: apply ------------------------------------------------------------------------
JsonObject outcome(Ctx& c, uint16_t bit) {
  JsonObject a = c.res["applied"][secName(bit)];
  if (a.isNull()) {
    a = c.res["applied"][secName(bit)].to<JsonObject>();
    a["result"] = "applied";
    a["messages"].to<JsonArray>();
  }
  return a;
}
// error: the area was applied in part ("partial"); the caller sets "error"
// where nothing of it was applied.
void note(Ctx& c, uint16_t bit, const char* text, bool error = false) {
  JsonObject a = outcome(c, bit);
  a["messages"].add(text);
  if (error && strcmp(a["result"] | "", "error") != 0) a["result"] = "partial";
}
void notef(Ctx& c, uint16_t bit, bool error, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
void notef(Ctx& c, uint16_t bit, bool error, const char* fmt, ...) {
  char m[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(m, sizeof(m), fmt, ap);
  va_end(ap);
  note(c, bit, m, error);
}

// Own meter by its id or the key of its measuring point (D67); key -> the point key.
bool ownMeter(const char* id, char key[9]) { return scanner::metersPointKey(id, key); }

// Measuring point of a meter line (D67) -> PointDetail. False if malformed.
bool parsePoint(JsonObjectConst p, scanner::PointDetail& d) {
  d = scanner::PointDetail{};
  if (!scanner::normaliseMeterId(p["id"] | "", d.ram.id)) return false;
  if (!scanner::parseMicro(p["offset"] | "0", d.ram.offset_u)) return false;
  if (p["prev_id"].is<const char*>() && !scanner::normaliseMeterId(p["prev_id"] | "", d.ram.prev_id)) return false;
  if (!scanner::parseMicro(p["prev_offset"] | "0", d.ram.prev_offset_u)) return false;
  auto date = [](JsonVariantConst v) -> uint32_t {
    const char* t = v | "";
    int y, m, dd;
    if (strlen(t) != 10 || sscanf(t, "%4d-%2d-%2d", &y, &m, &dd) != 3) return 0;
    return static_cast<uint32_t>(y * 10000 + m * 100 + dd);
  };
  for (JsonObjectConst c : p["changes"].as<JsonArrayConst>()) {
    if (d.ram.n_changes == scanner::kMaxChanges) break;
    scanner::MeterChange& x = d.changes[d.ram.n_changes];
    x.date = date(c["date"]);
    x.applied = date(c["applied"]);
    if (!x.date || !scanner::normaliseMeterId(c["old_id"] | "", x.old_id) ||
        !scanner::normaliseMeterId(c["new_id"] | "", x.new_id) || !scanner::parseMicro(c["old_end"] | "", x.old_end_u) ||
        !scanner::parseMicro(c["new_start"] | "", x.new_start_u) ||
        !scanner::parseMicro(c["offset_before"] | "", x.offset_before_u))
      return false;
    d.ram.n_changes++;
  }
  for (JsonObjectConst r : p["references"].as<JsonArrayConst>()) {
    if (d.ram.n_refs == scanner::kMaxRefs) break;
    scanner::RefReading& x = d.refs[d.ram.n_refs];
    x.date = date(r["date"]);
    if (!x.date || !scanner::normaliseMeterId(r["meter_id"] | "", x.meter_id) ||
        !scanner::parseMicro(r["value"] | "", x.value_u))
      return false;
    d.ram.n_refs++;
  }
  return true;
}

bool hexKey(const char* hex, uint8_t key[16]) {
  if (!hex || strlen(hex) != 32) return false;
  for (int i = 0; i < 16; ++i) {
    auto nib = [](char ch) -> int {
      if (ch >= '0' && ch <= '9') return ch - '0';
      if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
      if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
      return -1;
    };
    const int a = nib(hex[2 * i]), b = nib(hex[2 * i + 1]);
    if (a < 0 || b < 0) return false;
    key[i] = static_cast<uint8_t>(a << 4 | b);
  }
  return true;
}

void applyMeters(Ctx& c, JsonArrayConst list) {
  scanner::MeterEntry* snap = new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()];
  if (!snap) {
    note(c, kMeters, "zu wenig Arbeitsspeicher", true);
    return;
  }
  const size_t n = scanner::metersSnapshot(snap, scanner::metersCapacity());
  if (!c.own_loaded) {
    c.own_loaded = true;
    c.n_own = n;
    for (size_t i = 0; i < n; ++i) strlcpy(c.own[i], snap[i].cfg.id, sizeof(c.own[i]));
  }
  uint32_t added = 0, renamed = 0, keys = 0, points = 0;
  for (JsonObjectConst m : list) {
    char id[9];
    if (!scanner::normaliseMeterId(m["id"] | "", id)) continue;
    for (size_t i = 0; i < c.n_own; ++i)
      if (!strcmp(c.own[i], id)) c.own[i][0] = 0;
    const char* man = m["manufacturer"] | "";
    const char* name = m["name"] | "";
    int idx = -1;
    for (size_t i = 0; i < n; ++i)
      if (!strcmp(snap[i].cfg.id, id)) idx = static_cast<int>(i);
    if (idx < 0) {
      const scanner::MeterResult r = scanner::metersAdd(id, man, name);
      if (r == scanner::MeterResult::Ok) {
        scanner::metersSeedFromDiscovery(id);
        ++added;
      } else {
        if (r == scanner::MeterResult::Full)
          notef(c, kMeters, true, "Zähler %s nicht übernommen: Zählerliste voll (dieses Board nimmt %u)", id,
                static_cast<unsigned>(scanner::metersCapacity()));
        else
          notef(c, kMeters, true, "Zähler %s nicht übernommen: %s", id, scanner::toString(r));
        continue;
      }
    } else {
      if (strcmp(snap[idx].cfg.name, name) != 0 && scanner::metersRename(id, name) == scanner::MeterResult::Ok) ++renamed;
      if (strcmp(snap[idx].cfg.manufacturer, man) != 0)
        notef(c, kMeters, false, "Zähler %s: Hersteller auf diesem Gerät abweichend, nicht geändert", id);
    }
    if (m["point"].is<JsonObjectConst>()) {  // measuring point (D67)
      std::unique_ptr<scanner::PointDetail> pp(new (std::nothrow) scanner::PointDetail);  // only while restoring
      if (!pp || !parsePoint(m["point"].as<JsonObjectConst>(), *pp)) {
        notef(c, kMeters, true, "Zähler %s: Zählerwechsel/Ablesungen nicht lesbar, nicht übernommen", id);
      } else {
        const scanner::MeterResult pr = scanner::metersPointRestore(id, *pp);
        if (pr == scanner::MeterResult::Ok) ++points;
        else
          notef(c, kMeters, true, "Zähler %s: Zählerwechsel/Ablesungen nicht übernommen (%s)", id,
                pr == scanner::MeterResult::Exists ? "Kennung der Messstelle schon vergeben" : scanner::toString(pr));
      }
    }
    uint8_t key[16];
    const char* hex = m["key"] | "";
    if (*hex) {
      if (hexKey(hex, key) && scanner::metersSetKey(id, key) == scanner::MeterResult::Ok) ++keys;
      else notef(c, kMeters, true, "AES-Schlüssel für Zähler %s nicht gespeichert", id);
    }
    wmbus::secureZero(key, sizeof(key));
  }
  delete[] snap;
  JsonObject a = outcome(c, kMeters);  // summed up, the list may be spread over several lines (D72)
  a["added"] = (a["added"] | 0u) + added;
  a["renamed"] = (a["renamed"] | 0u) + renamed;
  a["keys"] = (a["keys"] | 0u) + keys;
  a["points"] = (a["points"] | 0u) + points;
}

// After the last line.
void finishMeters(Ctx& c) {
  if (!c.own_loaded) return;
  for (size_t i = 0; i < c.n_own; ++i)  // own meters that are not in the backup stay
    if (c.own[i][0]) notef(c, kMeters, false, "Zähler %s ist nicht in der Sicherung und bleibt eingetragen", c.own[i]);
  JsonObject a = outcome(c, kMeters);
  if (!(a["added"] | 0u) && !(a["renamed"] | 0u) && !(a["keys"] | 0u) && !(a["points"] | 0u) &&
      !strcmp(a["result"] | "", "applied"))
    a["result"] = "unchanged";
}

// MQTT and mail: password handling of a plain backup.
template <typename R, typename Apply>
void applyWithPassword(Ctx& c, uint16_t bit, JsonObjectConst v, Apply apply, const char* what) {
  JsonDocument a;
  a.set(v);
  a.remove("password_set");
  const bool missing = (v["password_set"] | false) && v["password"].isNull();
  R r = apply(a.as<JsonObjectConst>());
  if (r.code && !strcmp(r.code, "password_required")) {
    a["password_clear"] = true;
    r = apply(a.as<JsonObjectConst>());
  }
  if (a["password"].is<const char*>()) {
    char* p = const_cast<char*>(a["password"].as<const char*>());
    wmbus::secureZero(p, strlen(p));
  }
  if (r.code) {
    notef(c, bit, true, "%s nicht übernommen: %s", what, r.message ? r.message : r.code);
    outcome(c, bit)["result"] = "error";
    return;
  }
  outcome(c, bit);
  if (missing)
    notef(c, bit, false, "%s-Passwort ist nur in der verschlüsselten Sicherung enthalten: bitte auf der Seite %s prüfen", what, what);
}

void applyHardware(Ctx& c, JsonObjectConst line) {
  const char* src = line["board"] | "";
  if (strcmp(src, board::profile().id) != 0) {
    JsonObject a = outcome(c, kHardware);
    a["result"] = "skipped";
    notef(c, kHardware, false, "Anderes Board (%s, hier %s): Pins von Display, LED, Taste%s bleiben wie auf diesem Gerät", src,
          board::profile().id,
#ifdef MS_BOARD_CUSTOM
          " und Funkverdrahtung"
#else
          ""
#endif
    );
    return;
  }
  JsonObjectConst v = line["v"];
  if (v["display"].is<JsonObjectConst>() && v["display"].size()) {
    const display::Result r = display::applyConfig(v["display"]);
    if (r.code) notef(c, kHardware, true, "Display-Pins: %s", r.message ? r.message : r.code);
  }
  if (v["led"].is<JsonObjectConst>() && v["led"].size()) {
    const led::Result r = led::applyConfig(v["led"]);
    if (r.code) notef(c, kHardware, true, "LED-Pin: %s", r.message ? r.message : r.code);
  }
#ifdef MS_BOARD_CUSTOM
  JsonObjectConst cu = v["custom"];
  if (!cu.isNull()) {
    JsonDocument cur;
    board::customFillBackup(cur.to<JsonObject>());
    JsonDocument out;
    bool restart = false;
    JsonObjectConst rad = cu["radio"];
    if (!rad.isNull() && strcmp(rad["chip"] | "none", "none") != 0 &&
        JsonVariantConst(rad) != cur["radio"].as<JsonVariantConst>()) {
      const board::HwResult r = board::customSet(rad, out.to<JsonObject>(), restart);
      if (r.code) notef(c, kHardware, true, "Funkverdrahtung: %s", r.message ? r.message : r.code);
      else note(c, kHardware, "Funkverdrahtung gespeichert: wird beim nächsten Neustart geprüft");
    }
    JsonObjectConst sd = cu["sd"];
    if (!sd.isNull() && JsonVariantConst(sd) != cur["sd"].as<JsonVariantConst>()) {
      const board::HwResult r = board::customSetSd(sd, out.to<JsonObject>(), restart);
      if (r.code) notef(c, kHardware, true, "SD-Pins: %s", r.message ? r.message : r.code);
      else note(c, kHardware, "SD-Pins gespeichert: gelten ab dem nächsten Neustart");
    }
    c.restart_required = c.restart_required || restart;
  }
#endif
  outcome(c, kHardware);
}

void commitHistory(Ctx& c) {
  if (!c.imp_id[0]) return;
  uint32_t added = 0, kept = 0;
  const storage::Result r = storage::dayImportCommit(added, kept);
  JsonObject a = outcome(c, kHistory);
  if (r.code) {
    notef(c, kHistory, true, "Zähler %s: %s", c.imp_id, r.message ? r.message : r.code);
  } else {
    a["days_added"] = (a["days_added"] | 0u) + added;
    notef(c, kHistory, false, "Zähler %s: %lu Tage übernommen, %lu eigene Tage unverändert", c.imp_id,
          static_cast<unsigned long>(added), static_cast<unsigned long>(kept));
  }
  c.imp_id[0] = 0;
}

void applyDays(Ctx& c, const char* id_in, JsonArrayConst rows) {
  char id[9];
  if (!scanner::normaliseMeterId(id_in, id)) return;
  if (strcmp(id, c.imp_id) != 0) {
    commitHistory(c);
    if (!ownMeter(id, id)) {
      // shown once per meter: the first line of each meter starts here
      notef(c, kHistory, false, "Zähler %s ist kein eigener Zähler auf diesem Gerät: Historie übersprungen", id);
      strlcpy(c.imp_id, "-", sizeof(c.imp_id));
      return;
    }
    const storage::Result r = storage::dayImportBegin(id);
    if (r.code) {
      notef(c, kHistory, true, "Zähler %s: %s", id, r.message ? r.message : r.code);
      strlcpy(c.imp_id, "-", sizeof(c.imp_id));
      return;
    }
    strlcpy(c.imp_id, id, sizeof(c.imp_id));
  }
  if (!strcmp(c.imp_id, "-")) return;
  // rows -> newline separated text (reuses the chunk buffer, rows are short)
  char* buf = reinterpret_cast<char*>(c.chunk);
  size_t used = 0;
  auto flush = [&]() {
    if (!used) return;
    buf[used] = 0;
    const storage::Result r = storage::dayImportAppend(buf);
    if (r.code) notef(c, kHistory, true, "Zähler %s: %s", c.imp_id, r.message ? r.message : r.code);
    used = 0;
  };
  for (JsonVariantConst r : rows) {
    const char* s = r | "";
    const size_t n = strlen(s);
    if (!n || n > 120) continue;
    if (used + n + 2 > kChunk) flush();
    memcpy(buf + used, s, n);
    used += n;
    buf[used++] = '\n';
  }
  flush();
}

bool applyLine(Ctx& c, char* line, size_t len) {
  JsonDocument d;
  if (deserializeJson(d, line, len) != DeserializationError::Ok) return c.fail("bad_file", "Zeile nicht lesbar");
  const char* s = d["s"] | "";
  const uint16_t bit = secOfLine(s);
  if (!bit || !(c.want & bit)) return true;
  JsonObjectConst v = d["v"];
  if (!strcmp(s, "meters")) {
    applyMeters(c, d["v"].as<JsonArrayConst>());
  } else if (!strcmp(s, "currency")) {
    JsonDocument a;
    a["currency"] = d["v"];
    const costs::Result r = costs::applyGlobal(a.as<JsonObjectConst>());
    if (r.code) notef(c, kCosts, true, "Währung: %s", r.message ? r.message : r.code);
    else outcome(c, kCosts);
  } else if (!strcmp(s, "tariff")) {
    char id[9];
    if (!scanner::normaliseMeterId(d["id"] | "", id)) return true;
    if (!ownMeter(id, id)) {
      notef(c, kCosts, false, "Tarif für %s übersprungen: kein eigener Zähler auf diesem Gerät", id);
      return true;
    }
    JsonDocument out;
    const costs::Result r = costs::applyMeter(id, v, out.to<JsonObject>());
    if (r.code) notef(c, kCosts, true, "Tarif %s: %s", id, r.message ? r.message : r.code);
    else outcome(c, kCosts)["tariffs"] = (outcome(c, kCosts)["tariffs"] | 0) + 1;
  } else if (!strcmp(s, "radio")) {
    const radio::ProfileParams* p = radio::findProfile(v["profile"] | "");
    if (!p || !p->implemented || !radio::boardDriver().supports(*p)) {
      JsonObject a = outcome(c, kRadio);
      notef(c, kRadio, true, "Funkprofil %s wird vom Funkchip %s nicht unterstützt: bisheriges Profil bleibt",
            v["profile"] | "?", radio::boardDriver().info().family);
      (void)a;
    } else {
      scanner::RadioSettings rs = scanner::loadRadioSettings();
      rs.profile = p;
      if (v["autostart"].is<bool>()) rs.autostart = v["autostart"];
      if (!scanner::saveRadioSettings(rs)) note(c, kRadio, "Funkprofil nicht gespeichert (NVS)", true);
      else outcome(c, kRadio);
      if (scanner::radioStatus().profile != p && !scanner::requestProfile(p))
        note(c, kRadio, "Funkprofil gespeichert, gilt ab dem nächsten Neustart");
    }
  } else if (!strcmp(s, "discovery")) {
    // Only "mode" (D69). Files from before carry "enabled", which was on for
    // almost everyone by default: ignored, the list stays on request.
    const char* m = v["mode"] | "";
    if (!strcmp(m, "continuous") || !strcmp(m, "off")) {
      const bool cont = !strcmp(m, "continuous");
      if (cont != scanner::discoveryContinuous() &&
          !scanner::discoverySetMode(cont ? scanner::DiscoveryMode::Continuous : scanner::DiscoveryMode::Off))
        note(c, kRadio, "Geräteliste: zu wenig Speicher", true);
    }
    outcome(c, kRadio);
  } else if (!strcmp(s, "display")) {
    const display::Result r = display::applyConfig(v);
    if (r.code) notef(c, kDisplay, true, "Display: %s", r.message ? r.message : r.code);
    else outcome(c, kDisplay);
  } else if (!strcmp(s, "led")) {
    const led::Result r = led::applyConfig(v);
    if (r.code) notef(c, kDisplay, true, "LED: %s", r.message ? r.message : r.code);
    else outcome(c, kDisplay);
  } else if (!strcmp(s, "storage")) {
    const storage::Result r = storage::applyConfig(v);
    if (r.code) notef(c, kSystem, true, "Aufzeichnung: %s", r.message ? r.message : r.code);
    else outcome(c, kSystem);
  } else if (!strcmp(s, "update")) {
    const ota_online::Result r = ota_online::applySettings(v);
    if (r.code) notef(c, kSystem, true, "Online-Update: %s", r.message ? r.message : r.code);
    else outcome(c, kSystem);
  } else if (!strcmp(s, "modbus")) {
    // Slots only for measuring points that exist on this device.
    JsonDocument m;
    m.set(v);
    JsonObject sl = m["slots"];
    if (!sl.isNull()) {
      JsonDocument keep;
      JsonObject k = keep.to<JsonObject>();
      for (JsonPair kv : sl) {
        char pt[9];
        if (scanner::metersPointKey(kv.key().c_str(), pt)) k[static_cast<const char*>(pt)] = kv.value();
      }
      m["slots"] = k;
    }
    const modbus::Result r = modbus::applyConfig(m.as<JsonObjectConst>());
    if (r.code) notef(c, kModbus, true, "Modbus: %s", r.message ? r.message : r.code);
    else outcome(c, kModbus);
  } else if (!strcmp(s, "mqtt")) {
    applyWithPassword<mqtt::Result>(c, kMqtt, v, [](JsonObjectConst a) { return mqtt::applyConfig(a); }, "MQTT");
  } else if (!strcmp(s, "mail")) {
    applyWithPassword<mail::Result>(c, kMail, v, [](JsonObjectConst a) { return mail::applyConfig(a); }, "E-Mail");
  } else if (!strcmp(s, "hardware")) {
    applyHardware(c, d.as<JsonObjectConst>());
  } else if (!strcmp(s, "network")) {
    c.net.set(v);  // applied after everything else
  } else if (!strcmp(s, "day")) {
    if (!storage::mounted()) {
      if (outcome(c, kHistory)["messages"].size() == 0)
        note(c, kHistory, "kein Speichermedium eingebunden: Verbrauchshistorie nicht übernommen", true);
      return true;
    }
    applyDays(c, d["id"] | "", d["v"].as<JsonArrayConst>());
  }
  return true;  // runPass() wipes the line
}

// Fields of `want` that differ from `cur` (recursive). Passwords compare too.
bool differs(JsonVariantConst want, JsonVariantConst cur) {
  if (want.is<JsonObjectConst>()) {
    for (JsonPairConst kv : want.as<JsonObjectConst>()) {
      if (!strcmp(kv.key().c_str(), "password_set") || !strcmp(kv.key().c_str(), "roaming")) continue;
      if (differs(kv.value(), cur[kv.key()])) return true;
    }
    return false;
  }
  return want != cur;
}

void applyNetwork(Ctx& c) {
  if (c.net.isNull()) return;
  JsonObject v = c.net.as<JsonObject>();
  JsonObject a = outcome(c, kNetwork);
  // Identity of the previous device: its default hostname and AP name.
  char mine[5], other[5] = {0}, def[24];
  deviceSuffix(mine);
  strlcpy(other, c.hdr["source"]["device"] | "", sizeof(other));
  if (strcmp(mine, other) != 0) {
    snprintf(def, sizeof(def), "wmbusscope-%s", other);
    if (!strcmp(v["hostname"] | "", def)) {
      v.remove("hostname");
      notef(c, kNetwork, false, "Gerätename %s gehörte zum alten Gerät: dieses behält seinen eigenen", def);
    }
    char up[5];
    for (int i = 0; i < 5; ++i) up[i] = static_cast<char>(toupper(static_cast<unsigned char>(other[i])));
    snprintf(def, sizeof(def), "wMBusScope-%s", up);
    if (!strcmp(v["ap"]["ssid"] | "", def)) {
      v["ap"].remove("ssid");
      notef(c, kNetwork, false, "Geräte-WLAN %s gehörte zum alten Gerät: dieses behält seinen eigenen Namen", def);
    }
  }
  JsonDocument cur;
  net::fillBackup(cur.to<JsonObject>(), true);
  // Plain backup: the WLAN password is not in it.
  JsonObject sta = v["sta"];
  if (!sta.isNull() && (sta["password_set"] | false) && sta["password"].isNull()) {
    const bool same = !strcmp(sta["ssid"] | "", cur["sta"]["ssid"] | "") && (cur["sta"]["password_set"] | false);
    if (!same) {
      notef(c, kNetwork, false, "Heim-WLAN \"%s\" nicht übernommen: das Passwort steht nur in der verschlüsselten Sicherung",
            sta["ssid"] | "");
      v.remove("sta");
    }
  }
  if ((v["ap"]["password_set"] | false) && v["ap"]["password"].isNull())
    note(c, kNetwork, "eigenes AP-Passwort nur in der verschlüsselten Sicherung: das bisherige bleibt");
  if (v["roaming"].is<bool>() && v["roaming"].as<bool>() != net::roaming()) net::setRoaming(v["roaming"]);
  if (!differs(c.net.as<JsonVariantConst>(), cur.as<JsonVariantConst>())) {
    if (a["messages"].size() == 0) a["result"] = "unchanged";
    a["change"] = "none";
  } else {
    const bool auto_confirm = !net::staWanted();  // device in first setup: keep as soon as connected
    const net::Result r = net::applyCandidate(v, auto_confirm);
    if (r.code) {
      notef(c, kNetwork, true, "Netzwerk: %s", r.message);
    } else {
      a["change"] = auto_confirm ? "connecting" : "awaiting_confirmation";
      a["ssid"] = v["sta"]["ssid"] | (cur["sta"]["ssid"] | "");
      char host[40];
      strlcpy(host, v["hostname"] | (cur["hostname"] | ""), sizeof(host));
      a["hostname"] = static_cast<const char*>(host);
      if (!(v["sta"]["dhcp"] | true)) a["static_ip"] = v["sta"]["ip"];
      note(c, kNetwork, auto_confirm ? "Das Gerät verbindet sich jetzt mit dem Heim-WLAN"
                                     : "Neue Netzwerkeinstellungen werden getestet: auf der Seite Netzwerk bestätigen");
    }
  }
  // wipe passwords of both copies
  for (JsonDocument* doc : {&c.net, &cur}) {
    for (const char* sub : {"sta", "ap"}) {
      JsonVariant p = (*doc)[sub]["password"];
      if (p.is<const char*>()) wmbus::secureZero(const_cast<char*>(p.as<const char*>()), strlen(p.as<const char*>()));
    }
  }
}

void fillTarget(JsonObject o) { fillSource(o); }

void runRead(bool restore, JsonObject res) {
  Ctx* c = new (std::nothrow) Ctx();
  char pass[kMaxPassphrase + 1];
  uint16_t want;
  {
    Lock l;
    strlcpy(pass, g_job.pass, sizeof(pass));
    wmbus::secureZero(g_job.pass, sizeof(g_job.pass));
    want = g_job.sections;
    if (c) c->src.b = g_upload;
  }
  if (!c) {
    setJobError("low_memory", "zu wenig Arbeitsspeicher");
    return;
  }
  c->res = res;
  c->warn = res["warnings"].to<JsonArray>();
  c->line = static_cast<char*>(malloc(kMaxLine));
  c->chunk = static_cast<uint8_t*>(malloc(kChunk));
  auto done = [&]() {
    if (c->line) {
      wmbus::secureZero(c->line, kMaxLine);
      free(c->line);
    }
    if (c->chunk) free(c->chunk);
    delete c;
    wmbus::secureZero(pass, sizeof(pass));
  };
  if (!c->line || !c->chunk) {
    done();
    setJobError("low_memory", "zu wenig Arbeitsspeicher");
    return;
  }
  if (!c->src.b.present) {
    done();
    setJobError("not_found", "keine Sicherungsdatei hochgeladen");
    return;
  }
  uint8_t head[kHeaderLen];
  const int got = c->src.read(0, head, sizeof(head));
  c->encrypted = got == static_cast<int>(kHeaderLen) && looksEncrypted(head, sizeof(head));
  res["encrypted"] = c->encrypted;
  if (c->encrypted) {
    if (!pass[0]) {
      done();
      setJobError("passphrase_required", "verschlüsselte Sicherung: Passphrase eingeben");
      return;
    }
    if (!c->cipher.beginDecrypt(pass, head)) {
      done();
      setJobError("bad_file", "unbekanntes Verschlüsselungsformat");
      return;
    }
  }
  wmbus::secureZero(pass, sizeof(pass));

  // pass 1: whole file (tag, all lines, end line) before anything is applied
  if (c->encrypted && !verifyTag(*c)) {
    setJobError(c->code, c->msg);
    done();
    return;
  }
  if (!runPass(*c, checkLine, 0, restore ? 40 : 99)) {
    setJobError(c->code, c->msg);
    done();
    return;
  }
  if (!c->ended) {
    done();
    setJobError("bad_file", "Sicherung unvollständig (Ende fehlt)");
    return;
  }
  JsonObjectConst h = c->hdr.as<JsonObjectConst>();
  res["schema"] = h["schema"];
  res["firmware"] = h["firmware"];
  res["created_utc"] = h["created_utc"];
  res["secrets"] = h["secrets"];
  res["source"].set(h["source"]);
  fillTarget(res["target"].to<JsonObject>());
  const bool same_board = !strcmp(h["source"]["board"] | "", board::profile().id);
  char mine[5];
  deviceSuffix(mine);
  res["same_board"] = same_board;
  res["same_device"] = !strcmp(h["source"]["device"] | "", mine);
  if (c->present & kHardware) {
    JsonObject hw = secObj(*c, kHardware);
    hw["applicable"] = same_board;
    if (!same_board) hw["reason"] = "anderes Board: Pins bleiben wie auf diesem Gerät";
  }
  if (c->present & kHistory) secObj(*c, kHistory)["possible"] = storage::mounted();
  if ((c->present & kHistory) && !storage::mounted())
    c->warn.add("Kein Speichermedium eingebunden: die Verbrauchshistorie kann hier nicht wiederhergestellt werden");
  if (!restore) {
    done();
    return;
  }

  // pass 2: apply in file order, network at the end
  c->want = want & c->present;
  if (!(c->want & kHardware) || !same_board) c->want &= static_cast<uint16_t>(~kHardware);
  if ((want & kHardware) && !same_board && (c->present & kHardware)) {
    JsonObject a = outcome(*c, kHardware);
    a["result"] = "skipped";
    note(*c, kHardware, "anderes Board: Pins von Display, LED und Taste bleiben wie auf diesem Gerät");
  }
  api::serialLog("info", "backup: restore of sections 0x%03x started", c->want);
  const bool ok = runPass(*c, applyLine, 40, 95);
  finishMeters(*c);
  if (ok) commitHistory(*c);
  else if (c->imp_id[0] && strcmp(c->imp_id, "-") != 0) storage::dayImportAbort();
  if (!ok) {
    setJobError(c->code, c->msg);
    done();
    return;
  }
  if (c->want & kNetwork) applyNetwork(*c);
  JsonArray sel = res["restored"].to<JsonArray>();
  for (const auto& x : kSecNames)
    if (c->want & x.bit) sel.add(x.name);
  res["restart_required"] = c->restart_required;
  api::serialLog("info", "backup: restore finished");
  done();
}

void jobTask(void*) {
  Kind kind;
  {
    Lock l;
    kind = g_job.kind;
    g_job.phase = 2;
  }
  JsonDocument* res = new (std::nothrow) JsonDocument();
  if (!res) {
    setJobError("low_memory", "zu wenig Arbeitsspeicher");
  } else {
    JsonObject o = res->to<JsonObject>();
    if (kind == Kind::Export) runExport(o);
    else runRead(kind == Kind::Restore, o);
  }
  {
    Lock l;
    delete g_job.result;
    g_job.result = res;
    g_job.percent = 100;
    g_job.phase = 3;
    wmbus::secureZero(g_job.pass, sizeof(g_job.pass));
  }
  vTaskDelete(nullptr);
}

uint32_t startJob(Kind kind, JsonObjectConst in, Result& r) {
  if (app::ctx().safe_mode) {
    r = {"unavailable", "Abgesicherter Modus: Sicherung und Wiederherstellung sind gesperrt"};
    return 0;
  }
  const char* pass = in["passphrase"] | "";
  if (*pass && !validPassphrase(pass)) {
    r = {"invalid_argument", "Passphrase: 8 bis 64 druckbare Zeichen (ASCII)"};
    return 0;
  }
  Lock l;
  if (g_job.phase == 1 || g_job.phase == 2) {
    r = {"busy", "eine Sicherung oder Wiederherstellung läuft bereits"};
    return 0;
  }
  if (g_up_owner) {
    r = {"busy", "eine Datei wird gerade hochgeladen"};
    return 0;
  }
  if (kind != Kind::Export && !g_upload.present) {
    r = {"not_found", "keine Sicherungsdatei hochgeladen"};
    return 0;
  }
  delete g_job.result;
  g_job = Job{};
  g_job.id = kJobBase + ++g_job_seq;
  g_job.kind = kind;
  g_job.phase = 1;
  strlcpy(g_job.pass, pass, sizeof(g_job.pass));
  g_job.history = in["history"] | false;
  if (kind == Kind::Restore) {
    g_job.sections = 0;
    for (JsonVariantConst x : in["sections"].as<JsonArrayConst>())
      for (const auto& s : kSecNames)
        if (!strcmp(x | "", s.name)) g_job.sections |= s.bit;
  }
  if (xTaskCreatePinnedToCore(jobTask, "backup", 10240, nullptr, 1, nullptr, 0) != pdPASS) {
    wmbus::secureZero(g_job.pass, sizeof(g_job.pass));
    g_job.phase = 0;
    r = {"low_memory", "zu wenig Arbeitsspeicher für den Sicherungsauftrag"};
    return 0;
  }
  return g_job.id;
}

void dropUploadLocked() {
  if (g_upload.present && g_upload.in_file) removeFile(kUploadPath);
  g_upload = Blob{};
}

}  // namespace

// ---------------------------------------------------------------------------------------
void begin() { core::lazyMutex(g_mux); }

void loopOnce(uint32_t now_ms) {
  if (!storage::mounted()) return;
  Lock l;
  if (g_job.phase == 1 || g_job.phase == 2) return;
  if (!g_cleaned && !g_up_owner) {  // files of an earlier boot
    g_cleaned = true;
    if (!g_export.present) removeFile(kExportPath);
    if (!g_upload.present) removeFile(kUploadPath);
  }
  if (g_export.present && now_ms - g_export.at_ms > kKeepMs) {
    if (g_export.in_file) removeFile(kExportPath);
    g_export = Blob{};
  }
  if (g_upload.present && !g_up_owner && now_ms - g_upload.at_ms > kKeepMs) dropUploadLocked();
}

void fillStatus(JsonObject o) {
  o["medium"] = storage::mounted() ? storage::medium() : "none";
  o["history_possible"] = storage::mounted();
  o["max_upload"] = storage::mounted() ? kMaxUpload : kRamMax;
  o["schema"] = kSchema;
  o["passphrase_min"] = kMinPassphrase;
  o["passphrase_max"] = kMaxPassphrase;
  Lock l;
  JsonObject u = o["upload"].to<JsonObject>();
  u["present"] = g_upload.present;
  if (g_upload.present) {
    u["size"] = g_upload.size;
    u["encrypted"] = g_upload.encrypted;
    u["age_s"] = (millis() - g_upload.at_ms) / 1000;
  }
  u["receiving"] = g_up_owner != nullptr;
  JsonObject e = o["export"].to<JsonObject>();
  e["present"] = g_export.present;
  if (g_export.present) {
    e["job_id"] = g_export_job;
    e["filename"] = static_cast<const char*>(g_export_name);
    e["size"] = g_export.size;
    e["encrypted"] = g_export.encrypted;
  }
  if (g_job.id) {
    JsonObject j = o["job"].to<JsonObject>();
    j["id"] = g_job.id;
    j["type"] = g_job.kind == Kind::Export ? "backup_export" : g_job.kind == Kind::Inspect ? "backup_inspect" : "backup_restore";
    j["state"] = g_job.phase == 3 ? "done" : g_job.phase == 2 ? "running" : "queued";
  }
}

uint32_t startExport(JsonObjectConst in, Result& r) { return startJob(Kind::Export, in, r); }
uint32_t startInspect(JsonObjectConst in, Result& r) { return startJob(Kind::Inspect, in, r); }
uint32_t startRestore(JsonObjectConst in, Result& r) {
  if (strcmp(in["confirm"] | "", "RESTORE") != 0) {
    r = {"confirmation_required", "send {\"confirm\":\"RESTORE\"}"};
    return 0;
  }
  if (!in["sections"].is<JsonArrayConst>() || in["sections"].size() == 0) {
    r = {"invalid_argument", "sections: list of meters, costs, network, mqtt, mail, modbus, display, radio, system, hardware, history"};
    return 0;
  }
  for (JsonVariantConst x : in["sections"].as<JsonArrayConst>()) {
    bool known = false;
    for (const auto& s : kSecNames) known = known || !strcmp(x | "", s.name);
    if (!known) {
      r = {"invalid_argument", "sections: unknown name"};
      return 0;
    }
  }
  return startJob(Kind::Restore, in, r);
}

bool fillJob(uint32_t id, JsonObject o) {
  Lock l;
  if (id == 0 || id != g_job.id) return false;
  o["id"] = id;
  o["type"] = g_job.kind == Kind::Export ? "backup_export" : g_job.kind == Kind::Inspect ? "backup_inspect" : "backup_restore";
  o["state"] = g_job.phase == 3 ? "done" : g_job.phase == 2 ? "running" : "queued";
  o["percent"] = g_job.percent;
  if (g_job.phase == 3) {
    JsonObject res = o["result"].to<JsonObject>();
    res["ok"] = g_job.code == nullptr;
    res["code"] = g_job.code;
    res["message"] = g_job.code ? static_cast<const char*>(g_job.message) : nullptr;
    if (g_job.result) {
      for (JsonPairConst kv : g_job.result->as<JsonObjectConst>()) res[kv.key()].set(kv.value());
    }
  }
  return true;
}

Result discardUpload() {
  Lock l;
  if (g_job.phase == 1 || g_job.phase == 2) return {"busy", "eine Wiederherstellung läuft"};
  if (g_up_owner) return {"busy", "eine Datei wird gerade hochgeladen"};
  dropUploadLocked();
  return {};
}

Result uploadBegin(const void* owner, size_t total) {
  if (app::ctx().safe_mode) return {"unavailable", "Abgesicherter Modus: Wiederherstellung gesperrt"};
  Lock l;
  if (g_up_owner) return {"busy", "eine andere Datei wird gerade hochgeladen"};
  if (g_job.phase == 1 || g_job.phase == 2) return {"busy", "eine Sicherung oder Wiederherstellung läuft"};
  if (total == 0) return {"invalid_argument", "leere Datei"};
  dropUploadLocked();
  g_up_failed = false;
  if (total <= kRamMax) {
    g_upload.ram = makeBuf(total);
    if (g_upload.ram) {
      g_up_cap = total;
      g_up_owner = owner;
      return {};
    }
  }
  if (!storage::mounted()) return {"too_large", "Datei zu groß: ohne Speichermedium nur Sicherungen ohne Verbrauchshistorie"};
  if (total > kMaxUpload) return {"too_large", "Datei zu groß (höchstens 8 MB)"};
  if (!ensureDir()) return {"io_error", "Ordner auf dem Speichermedium nicht anlegbar"};
  g_up_file = openRetry(kUploadPath, "w");
  if (!g_up_file) return {"busy", "Speichermedium belegt, bitte erneut versuchen"};
  g_upload.in_file = true;
  g_up_cap = kMaxUpload;
  g_up_owner = owner;
  return {};
}

Result uploadWrite(const void* owner, const uint8_t* data, size_t len) {
  Lock l;
  if (owner != g_up_owner) return {"conflict", "kein Upload aktiv"};
  if (g_up_failed) return {"io_error", "Schreibfehler"};
  if (g_upload.size + len > g_up_cap) {
    g_up_failed = true;
    return {"too_large", "Datei größer als angekündigt"};
  }
  if (g_upload.in_file) {
    if (g_up_file.write(data, len) != len) {
      g_up_failed = true;
      return {"io_error", "Schreibfehler auf dem Speichermedium (voll?)"};
    }
  } else {
    memcpy(g_upload.ram.get() + g_upload.size, data, len);
  }
  if (g_upload.size == 0) g_upload.encrypted = looksEncrypted(data, len);
  g_upload.size += len;
  return {};
}

Result uploadEnd(const void* owner, JsonObject out) {
  Lock l;
  if (owner != g_up_owner) return {"conflict", "kein Upload aktiv"};
  if (g_upload.in_file) g_up_file.close();
  g_up_owner = nullptr;
  if (g_up_failed || g_upload.size == 0) {
    dropUploadLocked();
    return {"io_error", "Upload fehlgeschlagen"};
  }
  g_upload.present = true;
  g_upload.at_ms = millis();
  out["size"] = g_upload.size;
  out["encrypted"] = g_upload.encrypted;
  out["stored"] = g_upload.in_file ? storage::medium() : "ram";
  return {};
}

void uploadAbort(const void* owner) {
  Lock l;
  if (owner != g_up_owner) return;
  if (g_upload.in_file) g_up_file.close();
  g_up_owner = nullptr;
  dropUploadLocked();
}

Result download(uint32_t id, Download& out) {
  Lock l;
  if (!g_export.present || (id && id != g_export_job)) return {"not_found", "keine fertige Sicherung (älter als 30 min oder nicht erstellt)"};
  out.in_file = g_export.in_file;
  strlcpy(out.path, kExportPath, sizeof(out.path));
  out.ram = g_export.ram;
  out.size = g_export.size;
  strlcpy(out.filename, g_export_name, sizeof(out.filename));
  out.mime = g_export.encrypted ? "application/octet-stream" : "application/x-ndjson";
  if (out.in_file && !storage::mounted()) return {"unavailable", "Speichermedium nicht eingebunden"};
  return {};
}

}  // namespace backup
