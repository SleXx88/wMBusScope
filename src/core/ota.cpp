#include "ota.h"
#include "fw_version.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <sdkconfig.h>
#include <string.h>

#include "api/commands.h"
#include "api/serial_api.h"
#include "api/web_assets.h"
#include "app_context.h"
#include "board_profile.h"
#include "scanner/radio_task.h"

#ifndef MS_PIOENV
#error "MS_PIOENV missing: tools/pio_web_embed.py must run as extra script"
#endif

// Arduino core: keep a new firmware "pending" until loopOnce() has seen it run
// (esp32-hal-misc.c marks it valid right away otherwise).
extern "C" bool verifyRollbackLater() { return true; }

namespace ota {

// ---- image descriptor --------------------------------------------------------
// Found in the uploaded image by its magic. Only the descriptor itself holds
// these bytes: the search below compares against this very object.
struct ImageDesc {
  char magic[8];      // "WMBSIMG1", no terminator
  uint32_t layout;    // partition layout generation; raise when a table changes
  char board[32];     // PlatformIO environment = board profile id
  char version[32];   // MS_FW_VERSION
  char chip[12];      // CONFIG_IDF_TARGET
};
constexpr uint32_t kLayout = 1;
extern "C" __attribute__((used, aligned(4))) const ImageDesc kWmbsImageDesc = {
    {'W', 'M', 'B', 'S', 'I', 'M', 'G', '1'}, kLayout, MS_PIOENV, MS_FW_VERSION, CONFIG_IDF_TARGET};

namespace {

enum class St : uint8_t { Idle, Receiving, Verifying, Restarting, Failed };
const char* toString(St s) {
  switch (s) {
    case St::Receiving: return "receiving";
    case St::Verifying: return "verifying";
    case St::Restarting: return "restarting";
    case St::Failed: return "failed";
    default: return "idle";
  }
}

// Outcome of the last update, kept in NVS ("ms_ota"): written at start,
// finish and confirmation only.
enum Last : uint8_t { LastNone = 0, LastOk = 1, LastRolledBack = 2, LastFailed = 3, LastPending = 4 };
const char* lastString(uint8_t r) {
  switch (r) {
    case LastOk: return "ok";
    case LastRolledBack: return "rolled_back";
    case LastFailed: return "failed";
    case LastPending: return "pending";
    default: return nullptr;
  }
}

SemaphoreHandle_t g_mtx = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(g_mtx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mtx); }
};

volatile St g_st = St::Idle;
const void* g_owner = nullptr;
size_t g_total = 0;      // content length (upper bound, 0 = unknown)
size_t g_written = 0;    // image bytes received
uint32_t g_last_data_ms = 0;
uint32_t g_started_ms = 0;
char g_error[128] = "";
bool g_was_scanning = false;
app::State g_prev_state = app::State::Idle;

// header check (first bytes of the image)
uint8_t g_head[40];
size_t g_head_n = 0;
bool g_update_begun = false;
// descriptor search
size_t g_match = 0;          // magic bytes matched so far
uint8_t g_desc_buf[sizeof(ImageDesc)];
size_t g_desc_n = 0;         // bytes of a candidate descriptor collected
bool g_desc_found = false;
ImageDesc g_new{};

// boot state
bool g_pending_verify = false;
bool g_confirmed = false;
uint8_t g_last = LastNone;
char g_last_ver[32] = "";
char g_last_from[32] = "";

void setError(const char* msg) {
  strlcpy(g_error, msg ? msg : "", sizeof(g_error));
}

void saveLast(uint8_t res, const char* ver, const char* from, const char* part) {
  Preferences p;
  if (!p.begin("ms_ota", false)) return;
  p.putUChar("res", res);
  if (ver) p.putString("ver", ver);
  if (from) p.putString("from", from);
  if (part) p.putString("part", part);
  p.end();
  g_last = res;
  if (ver) strlcpy(g_last_ver, ver, sizeof(g_last_ver));
  if (from) strlcpy(g_last_from, from, sizeof(g_last_from));
}

void enterMaintenance() {
  g_was_scanning = scanner::radioStatus().state == scanner::RadioState::Scanning;
  if (g_was_scanning) scanner::requestStop(500);
  g_prev_state = app::ctx().state;
  app::ctx().state = app::State::Maintenance;
  api::serialLog("warn", "firmware update: reception paused");
}

void leaveMaintenance() {
  app::ctx().state = g_prev_state;
  if (g_was_scanning) scanner::requestStart(500);
  scanner::noteGap("firmware_update", millis() - g_started_ms);
  g_was_scanning = false;
}

// Locked. Ends a running upload with an error, radio back on.
void failLocked(const char* why) {
  if (g_update_begun) Update.abort();
  g_update_begun = false;
  const bool was_active = g_st == St::Receiving || g_st == St::Verifying;
  setError(why);
  g_st = St::Failed;
  g_owner = nullptr;
  if (was_active) {
    leaveMaintenance();
    api::serialLog("error", "firmware update failed: %s", why);
  }
}

// First bytes: an app image for this chip?
const char* checkHead() {
  if (g_head[0] == 0xFF)
    return "Das ist die Datei für die Erstinstallation (…-komplett.bin). Für das Update die Datei …-firmware.bin nehmen.";
  if (g_head[0] != 0xE9) return "Keine Firmware-Datei für den ESP32 (falsches Dateiformat).";
  const uint16_t chip = static_cast<uint16_t>(g_head[12] | (g_head[13] << 8));
  if (chip != CONFIG_IDF_FIRMWARE_CHIP_ID)
    return "Die Firmware ist für einen anderen ESP32-Typ gebaut (z. B. ESP32-S3 statt ESP32).";
  // esp_app_desc_t follows the image header (24 bytes) and the first segment header (8 bytes).
  const uint32_t magic = g_head[32] | (g_head[33] << 8) | (g_head[34] << 16) | (static_cast<uint32_t>(g_head[35]) << 24);
  if (magic != ESP_APP_DESC_MAGIC_WORD)
    return "Keine Anwendungs-Firmware (vermutlich die Datei für die Erstinstallation, …-komplett.bin).";
  return nullptr;
}

void scanForDesc(const uint8_t* d, size_t n) {
  const uint8_t* magic = reinterpret_cast<const uint8_t*>(kWmbsImageDesc.magic);
  for (size_t i = 0; i < n && !g_desc_found; ++i) {
    const uint8_t b = d[i];
    if (g_match < sizeof(kWmbsImageDesc.magic)) {
      if (b == magic[g_match]) {
        g_desc_buf[g_match++] = b;
      } else {
        g_match = b == magic[0] ? 1 : 0;  // 'W' occurs once in the magic
        if (g_match) g_desc_buf[0] = b;
      }
      g_desc_n = g_match;
      continue;
    }
    g_desc_buf[g_desc_n++] = b;
    if (g_desc_n == sizeof(ImageDesc)) {
      ImageDesc c;
      memcpy(&c, g_desc_buf, sizeof(c));
      const bool sane = memchr(c.board, 0, sizeof(c.board)) && memchr(c.version, 0, sizeof(c.version)) &&
                        memchr(c.chip, 0, sizeof(c.chip));
      if (sane) {
        g_new = c;
        g_desc_found = true;
      } else {
        g_match = 0;  // not a descriptor: keep looking
        g_desc_n = 0;
      }
    }
  }
}

// Locked. Descriptor found: true (and failed) if the image is not for this device.
bool descMismatchLocked() {
  if (strcmp(g_new.board, kWmbsImageDesc.board) != 0) {
    char msg[128];
    snprintf(msg, sizeof(msg), "Firmware für ein anderes Board (%s, dieses Gerät: %s).", g_new.board,
             kWmbsImageDesc.board);
    failLocked(msg);
    return true;
  }
  if (g_new.layout != kLayout || strcmp(g_new.chip, kWmbsImageDesc.chip) != 0) {
    failLocked("Die Firmware braucht eine andere Speicheraufteilung: bitte einmal über USB installieren.");
    return true;
  }
  return false;
}

}  // namespace

const char* boardId() { return kWmbsImageDesc.board; }

void begin() {
  if (!g_mtx) g_mtx = xSemaphoreCreateMutex();
  const esp_partition_t* run = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  g_pending_verify = run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  Preferences p;
  String part;
  if (p.begin("ms_ota", true)) {
    g_last = p.getUChar("res", LastNone);
    strlcpy(g_last_ver, p.getString("ver", "").c_str(), sizeof(g_last_ver));
    strlcpy(g_last_from, p.getString("from", "").c_str(), sizeof(g_last_from));
    part = p.getString("part", "");
    p.end();
  }
  if (g_last == LastPending) {
    if (run && part == run->label) {
      // The new firmware runs. Without rollback state (older bootloader) it is good now.
      if (!g_pending_verify) saveLast(LastOk, nullptr, nullptr, nullptr);
    } else {
      // Back on the previous firmware: the new one did not come up (or USB flash in between).
      saveLast(esp_ota_get_last_invalid_partition() ? LastRolledBack : LastNone, nullptr, nullptr, nullptr);
    }
  }
  // Installed by other means since (USB): the stored result is about another firmware.
  if (g_last != LastPending && g_last != LastNone && strcmp(kWmbsImageDesc.version, g_last_ver) != 0 &&
      strcmp(kWmbsImageDesc.version, g_last_from) != 0)
    g_last = LastNone;
  api::serialLog(g_pending_verify ? "warn" : "info", "ota: slot=%s%s last=%s", run ? run->label : "?",
                 g_pending_verify ? " (new firmware, not yet confirmed)" : "",
                 lastString(g_last) ? lastString(g_last) : "none");
}

void loopOnce(uint32_t now) {
#ifdef MS_OTA_TEST_CRASH
  // Test build only (rollback test, docs/dev/TEST_REPORT.md): crash 15 s after boot.
  if (now > 15000) {
    api::serialLog("error", "MS_OTA_TEST_CRASH: deliberate crash");
    delay(100);
    ::abort();
  }
#endif
  if (g_pending_verify && !g_confirmed) {
    const auto& c = app::ctx();
    const bool radio_failed = board::radioConfigured() && c.hw.radio_probed &&
                              !(c.hw.radio.family_ok && c.hw.radio.write_readback_ok);
    if (radio_failed && now > 5000) {
      // The previous firmware found the radio; go back to it.
      api::serialLog("error", "ota: radio not working with the new firmware, rolling back");
      saveLast(LastRolledBack, nullptr, nullptr, nullptr);
      delay(100);
      esp_ota_mark_app_invalid_rollback_and_reboot();
    } else if (now >= kConfirmAfterMs) {
      if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        g_confirmed = true;
        g_pending_verify = false;
        saveLast(LastOk, nullptr, nullptr, nullptr);
        api::serialLog("info", "ota: new firmware confirmed");
      }
    }
  }
  if (g_mtx && g_st == St::Receiving && now - g_last_data_ms > kStallTimeoutMs) {
    Lock l;
    if (g_st == St::Receiving && now - g_last_data_ms > kStallTimeoutMs)
      failLocked("Übertragung abgebrochen (keine Daten mehr vom Browser).");
  }
}

Result start(const void* owner, size_t content_length) {
  if (!g_mtx) return {"unavailable", "update not initialised"};
  Lock l;
  if (g_st == St::Receiving || g_st == St::Verifying) {
    if (owner == g_owner) return {};
    return {"busy", "Es läuft bereits ein Update."};
  }
  if (g_st == St::Restarting) return {"busy", "Das Gerät startet gerade neu."};
  if (g_pending_verify && !g_confirmed)
    return {"busy", "Die neue Firmware wird noch geprüft (1 Minute nach dem Start). Bitte kurz warten."};
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  if (!next) return {"unavailable", "Keine Partition für Updates (Partitionstabelle ohne zweiten App-Bereich)."};
  if (content_length && content_length > next->size + 4096)
    return {"too_large", "Die Datei ist größer als der Platz für die Firmware."};
  g_owner = owner;
  g_total = content_length;
  g_written = 0;
  g_head_n = 0;
  g_update_begun = false;
  g_match = 0;
  g_desc_n = 0;
  g_desc_found = false;
  g_error[0] = 0;
  g_started_ms = g_last_data_ms = millis();
  g_st = St::Receiving;
  enterMaintenance();
  return {};
}

Result write(const void* owner, const uint8_t* d, size_t n) {
  if (!g_mtx) return {"unavailable", "update not initialised"};
  Lock l;
  if (g_st != St::Receiving || owner != g_owner) return {"conflict", g_error[0] ? g_error : "no update running"};
  g_last_data_ms = millis();
  const bool had_desc = g_desc_found;
  scanForDesc(d, n);
  // Wrong board: stop as soon as the descriptor has been seen, not after the whole file.
  if (g_desc_found && !had_desc && descMismatchLocked()) return {"invalid_image", g_error};
  size_t off = 0;
  if (!g_update_begun) {
    // Collect the header before touching the flash.
    while (g_head_n < sizeof(g_head) && off < n) g_head[g_head_n++] = d[off++];
    if (g_head_n < sizeof(g_head)) return {};
    if (const char* why = checkHead()) {
      failLocked(why);
      return {"invalid_image", g_error};
    }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
      failLocked("Update konnte nicht beginnen (Flash-Bereich).");
      return {"unavailable", g_error};
    }
    g_update_begun = true;
    if (Update.write(g_head, g_head_n) != g_head_n) {
      failLocked("Schreiben in den Flash fehlgeschlagen.");
      return {"io_error", g_error};
    }
    g_written = g_head_n;
  }
  if (off < n) {
    if (Update.write(const_cast<uint8_t*>(d + off), n - off) != n - off) {
      failLocked(Update.getError() == UPDATE_ERROR_SPACE ? "Die Datei ist größer als der Platz für die Firmware."
                                                          : "Schreiben in den Flash fehlgeschlagen.");
      return {"io_error", g_error};
    }
    g_written += n - off;
  }
  return {};
}

Result finish(const void* owner) {
  if (!g_mtx) return {"unavailable", "update not initialised"};
  Lock l;
  if (g_st != St::Receiving || owner != g_owner) return {"conflict", g_error[0] ? g_error : "no update running"};
  if (!g_update_begun) {
    failLocked("Die Datei ist zu klein für eine Firmware.");
    return {"invalid_image", g_error};
  }
  if (!g_desc_found) {
    failLocked("Keine wMBusScope-Firmware ab Version 1.0.0 (Kennung fehlt). Ältere Versionen nur über USB.");
    return {"invalid_image", g_error};
  }
  if (descMismatchLocked()) return {"invalid_image", g_error};
  g_st = St::Verifying;
  // Checks length, checksum and SHA-256 of the image, then switches the boot slot.
  if (!Update.end(true)) {
    g_update_begun = false;  // end() has released it
    failLocked(Update.getError() == UPDATE_ERROR_MAGIC_BYTE ? "Ungültige Firmware-Datei."
                                                            : "Prüfung der Firmware fehlgeschlagen (Datei beschädigt?).");
    return {"invalid_image", g_error};
  }
  g_update_begun = false;
  const esp_partition_t* next = esp_ota_get_boot_partition();
  saveLast(LastPending, g_new.version, kWmbsImageDesc.version, next ? next->label : "");
  g_st = St::Restarting;
  g_owner = nullptr;
  api::serialLog("warn", "firmware update: %u bytes, version %s, restarting", static_cast<unsigned>(g_written),
                 g_new.version);
  api::scheduleRestart(1500);  // after the response; keeps meter readings and the flash log
  return {};
}

void abort(const void* owner, const char* why) {
  if (!g_mtx) return;
  Lock l;
  if (g_st == St::Receiving && owner == g_owner) failLocked(why);
}

bool busy() { return g_st == St::Receiving || g_st == St::Verifying; }
bool restarting() { return g_st == St::Restarting; }

int percent() {
  if (g_st == St::Restarting) return 100;
  if (!g_total) return -1;
  const size_t p = g_written * 100 / g_total;
  return p > 99 ? 99 : static_cast<int>(p);
}

const char* lastError() { return g_error; }

const char* newVersion() { return g_desc_found ? g_new.version : ""; }

bool rolledBack(const char* version) {
  return version && version[0] && g_last == LastRolledBack && !strcmp(g_last_ver, version);
}

void fill(JsonObject o) {
  o["state"] = toString(g_st);
  JsonObject pr = o["progress"].to<JsonObject>();
  pr["bytes"] = g_written;
  if (g_total) pr["total"] = g_total;
  else pr["total"] = nullptr;
  const int pc = percent();
  if (pc >= 0) pr["percent"] = pc;
  else pr["percent"] = nullptr;
  if (g_error[0]) o["error"] = g_error;
  else o["error"] = nullptr;
  if (g_desc_found && g_st != St::Idle) o["new_version"] = g_new.version;

  JsonObject r = o["running"].to<JsonObject>();
  r["version"] = kWmbsImageDesc.version;
  r["board"] = kWmbsImageDesc.board;
  r["chip"] = kWmbsImageDesc.chip;
  const esp_partition_t* run = esp_ota_get_running_partition();
  if (run) {
    r["slot"] = static_cast<const char*>(run->label);
    r["slot_bytes"] = run->size;
  }
  r["confirmed"] = !g_pending_verify;
  if (g_pending_verify) {
    const uint32_t up = millis();
    r["confirm_in_s"] = up >= kConfirmAfterMs ? 0 : (kConfirmAfterMs - up + 999) / 1000;
  }
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  if (next) o["max_image_bytes"] = next->size;
  else o["max_image_bytes"] = nullptr;
  o["available"] = next != nullptr && !app::ctx().safe_mode;
  o["rollback"] = true;
  o["signature_check"] = false;

  JsonObject w = o["web"].to<JsonObject>();
  w["embedded"] = true;
  w["files"] = api::webAssetsCount();
  w["bytes"] = api::webAssetsBytes();
  w["hash"] = api::webAssetsHash();

  JsonObject last = o["last"].to<JsonObject>();
  const char* ls = lastString(g_last);
  if (ls) last["result"] = ls;
  else last["result"] = nullptr;
  if (ls && g_last_ver[0]) last["version"] = g_last_ver;
  if (ls && g_last_from[0]) last["from"] = g_last_from;
}

}  // namespace ota
