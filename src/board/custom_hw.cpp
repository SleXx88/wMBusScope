#include "custom_hw.h"

#include "board_profile.h"

#ifdef MS_BOARD_CUSTOM

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include <math.h>

#include "api/serial_api.h"
#include "board/status_led.h"
#include "core/gpio_check.h"
#include "core/lazy_mutex.h"
#include "display/oled.h"
#include "hwcfg.h"
#include "radio/chip_ident.h"

namespace board {
namespace {

constexpr const char* kNs = "ms_hw";
constexpr uint32_t kStableMs = 60000;

#if CONFIG_IDF_TARGET_ESP32S3
#define MS_CUSTOM_ID "custom_esp32s3"
#define MS_CUSTOM_NAME "Eigenbau ESP32-S3"
#else
#define MS_CUSTOM_ID "custom_esp32"
#define MS_CUSTOM_NAME "Eigenbau ESP32"
#endif

// No display, LED or battery in the profile: display and LED pins are user
// settings of their own modules.
Profile makeProfile(const hwcfg::RadioConfig& c, const hwcfg::SdConfig& sd) {
  Profile p{};
  p.id = MS_CUSTOM_ID;
  p.name = MS_CUSTOM_NAME;
  p.radio_family = "none";
  p.radio_sck = p.radio_miso = p.radio_mosi = p.radio_cs = p.radio_rst = -1;
  p.radio_dio0 = p.radio_dio1 = p.radio_dio2 = p.radio_busy = p.radio_tcxo_en = -1;
  p.i2c_sda = p.i2c_scl = p.oled_rst = -1;
  p.sd_sck = sd.sck;
  p.sd_miso = sd.miso;
  p.sd_mosi = sd.mosi;
  p.sd_cs = sd.cs;
  p.led = p.bat_adc = -1;
  if (c.chip == hwcfg::Chip::None) return p;
  const bool sx1262 = c.chip == hwcfg::Chip::Sx1262;
  p.name = sx1262 ? MS_CUSTOM_NAME " (SX1262)"
                  : c.chip == hwcfg::Chip::Cc1101 ? MS_CUSTOM_NAME " (CC1101)" : MS_CUSTOM_NAME " (SX1276)";
  p.radio_family = hwcfg::toString(c.chip);
  p.radio_sck = c.sck;
  p.radio_miso = c.miso;
  p.radio_mosi = c.mosi;
  p.radio_cs = c.cs;
  p.radio_rst = c.rst;
  p.radio_dio1 = c.irq;
  if (sx1262) {
    p.radio_busy = c.busy;
    p.sx126x_tcxo = c.tcxo_code;
    p.sx126x_dio2_rf_switch = c.dio2_rf_switch != 0;
  }
  p.radio_tcxo_en = c.tcxo_en;  // SX1276 only, else -1 (clearUnused)
  p.radio_rxen = c.rxen;
  p.radio_txen = c.txen;
  return p;
}

Profile g_profile = makeProfile(hwcfg::RadioConfig{}, hwcfg::SdConfig{});
hwcfg::Store g_store;
hwcfg::SdConfig g_sd;
bool g_trial_running = false;  // the candidate is in use since this boot
bool g_trial_passed = false;   // chip and wiring test ok, waiting for kStableMs

SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(core::lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

bool save(const hwcfg::Store& s) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("cfg", &s, sizeof(s)) == sizeof(s);  // one blob: never half written
  p.end();
  return ok;
}

bool saveSd(const hwcfg::SdConfig& c) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("sd", &c, sizeof(c)) == sizeof(c);
  p.end();
  return ok;
}

void load(hwcfg::Store& s, hwcfg::SdConfig& sd) {
  s = hwcfg::Store{};
  sd = hwcfg::SdConfig{};
  Preferences p;
  if (!p.begin(kNs, true)) return;
  hwcfg::Store t;
  const size_t n = p.getBytes("cfg", &t, sizeof(t));
  hwcfg::SdConfig c;
  if (p.getBytesLength("sd") == sizeof(c) && p.getBytes("sd", &c, sizeof(c)) == sizeof(c)) sd = c;
  p.end();
  if (n == sizeof(t) && t.version == hwcfg::Store::kVersion) s = t;
}

bool lastResetWasCrash() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_BROWNOUT: return true;
    default: return false;
  }
}

const char* reasonText(const hwcfg::Trial& t, hwcfg::Chip chip) {
  using R = hwcfg::Reason;
  const bool cc1101 = chip == hwcfg::Chip::Cc1101;
  switch (t.reason) {
    case R::None: return nullptr;
    case R::NoResponse: return "Kein Funkchip antwortet. Versorgung (3,3 V), GND, SCK, MISO, MOSI und CS prüfen";
    case R::WrongChip:
      if (t.found == hwcfg::Found::Cc1101) return "An diesen Pins antwortet ein CC1101 statt des eingestellten Chips";
      if (t.found == hwcfg::Found::Sx127x) return "An diesen Pins antwortet ein SX1276 statt des eingestellten Chips";
      if (t.found == hwcfg::Found::Sx126x) return "An diesen Pins antwortet ein SX1262 statt des eingestellten Chips";
      return "Es antwortet ein unbekannter Chip, oder die SPI-Leitungen sind gestört";
    case R::ReadbackFailed: return "Der Chip antwortet, übernimmt aber keine Werte. MOSI und Kabellänge prüfen";
    case R::ResetNoEffect: return "Der Reset-Pin hat keine Wirkung. RST prüfen";
    case R::BusyNoSignal: return "Der BUSY-Pin zeigt kein Signal. BUSY prüfen";
    case R::IrqNoSignal: return cc1101 ? "Der Interrupt-Pin zeigt kein Signal. GDO0 oder GDO2 prüfen"
                                  : "Der Interrupt-Pin zeigt kein Signal. DIO1 prüfen";
    case R::ChipSetup:
      if (cc1101) return "Der Chip antwortet, startet den Empfang aber nicht. Versorgung und Kabellänge prüfen";
      return "Der Chip antwortet, startet aber nicht. Beim SX1262 die TCXO-Spannung prüfen";
    case R::Crashed: return "Das Gerät ist mit dieser Belegung abgestürzt";
    case R::Interrupted: return "Das Gerät wurde mehrfach neu gestartet, bevor der Test abgeschlossen war";
  }
  return nullptr;
}

void fillConfig(JsonObject o, const hwcfg::RadioConfig& c) {
  o["chip"] = hwcfg::toString(c.chip);
  if (c.chip == hwcfg::Chip::None) return;
  o["sck"] = c.sck;
  o["miso"] = c.miso;
  o["mosi"] = c.mosi;
  o["cs"] = c.cs;
  if (c.chip != hwcfg::Chip::Cc1101) o["rst"] = c.rst;
  o["irq"] = c.irq;
  if (c.chip == hwcfg::Chip::Sx1262) {
    o["busy"] = c.busy;
    o["tcxo_v"] = hwcfg::tcxoDecivolt(c.tcxo_code) / 10.0;
    o["dio2_rf_switch"] = c.dio2_rf_switch != 0;
  }
  if (c.chip == hwcfg::Chip::Sx1276) o["tcxo_en"] = c.tcxo_en;
  o["rxen"] = c.rxen;
  o["txen"] = c.txen;
}

// A failed or running candidate is what the user is working on.
const hwcfg::RadioConfig& current() {
  return g_store.trial.phase == hwcfg::Phase::None ? g_store.active : g_store.candidate;
}

const char* freePinCheck(int pin, bool need_output, void*) {
  if (const char* e = core::gpioChipProblem(pin, need_output)) return e;
  if (display::usesPin(pin)) return "wird vom Display oder dessen Taste verwendet";
  if (led::pin() == pin) return "wird von der Status-LED verwendet";
  return nullptr;
}

bool radioUses(int pin) {
  return hwcfg::usesPin(g_store.active, pin) ||
         (g_store.trial.phase != hwcfg::Phase::None && g_store.trial.phase != hwcfg::Phase::Failed &&
          hwcfg::usesPin(g_store.candidate, pin));
}

const char* radioPinCheck(int pin, bool need_output, void*) {
  return hwcfg::usesPin(g_sd, pin) ? "wird von der SD-Karte verwendet" : freePinCheck(pin, need_output, nullptr);
}

const char* sdPinCheck(int pin, bool need_output, void*) {
  return radioUses(pin) ? "wird vom Funkmodul verwendet" : freePinCheck(pin, need_output, nullptr);
}

const char* problemText(const hwcfg::Problem& p) {
  static char msg[160];
  if (p.pin >= 0) snprintf(msg, sizeof(msg), "%s (GPIO %d): %s", p.field, p.pin, p.text);
  else snprintf(msg, sizeof(msg), "%s: %s", p.field, p.text);
  return msg;
}

bool readPin(const char* key, JsonVariantConst v, int8_t& pin, HwResult& r) {
  static char msg[96];
  if (!v.is<int>() || v.as<int>() < -1 || v.as<int>() > core::gpioMax()) {
    snprintf(msg, sizeof(msg), "%s: GPIO-Nummer 0 bis %d oder -1 (nicht verbunden)", key, core::gpioMax());
    r = {"invalid_argument", msg};
    return false;
  }
  pin = static_cast<int8_t>(v.as<int>());
  return true;
}

HwResult unknownField(const char* key) {
  static char msg[96];
  snprintf(msg, sizeof(msg), "unbekanntes Feld: %.40s", key);
  return {"invalid_argument", msg};
}

void fillSd(JsonObject o) {
  o["sck"] = g_sd.sck;
  o["miso"] = g_sd.miso;
  o["mosi"] = g_sd.mosi;
  o["cs"] = g_sd.cs;
}

// Hints that matter for a radio line. Missing pull resistors do not: the radio
// drives its outputs. GPIO 5 and 15 of the classic ESP32 only select the SDIO
// timing and the boot messages.
const char* radioPinWarning(int pin) {
#if !CONFIG_IDF_TARGET_ESP32S3
  if (pin == 5 || pin == 15 || pin >= 34) return nullptr;
#endif
  return core::gpioWarning(pin);
}

void fillWarnings(JsonArray a, const hwcfg::RadioConfig& c) {
  hwcfg::forEachPin(
      c,
      [](const char* field, int8_t pin, bool, void* v) {
        const char* w = radioPinWarning(pin);
        if (w == nullptr) return;
        char b[128];
        snprintf(b, sizeof(b), "%s (GPIO %d): %s", field, pin, w);
        static_cast<JsonArray*>(v)->add(b);  // char[] is copied
      },
      &a);
  if (c.chip == hwcfg::Chip::Sx1276 && c.irq < 0)
    a.add("Ohne DIO1 wird der Empfangspuffer nur abgefragt. Bei viel Last können Telegramme verloren gehen");
  if (c.chip == hwcfg::Chip::Sx1276 && c.rst < 0)
    a.add("Ohne RST lässt sich ein hängender Funkchip nur durch Trennen der Versorgung zurücksetzen");
  if (c.chip == hwcfg::Chip::Cc1101)
    a.add("Das Modul muss für 868 MHz gebaut sein. Ein 433-MHz-Modul besteht den Test ebenfalls, empfängt aber fast nichts");
}

HwResult proposeAndSave(const hwcfg::RadioConfig& c, JsonObject out, bool& restart) {
  const hwcfg::Problem p = hwcfg::validate(c, radioPinCheck, nullptr);
  if (!p.ok()) return {"validation_failed", problemText(p)};
  hwcfg::Store s = g_store;
  hwcfg::propose(s, c);
  if (!save(s)) return {"storage_error", "Speichern im Flash fehlgeschlagen"};
  g_store = s;
  g_trial_passed = false;  // a running trial must not confirm the new candidate
  fillConfig(out["candidate"].to<JsonObject>(), c);
  fillWarnings(out["warnings"].to<JsonArray>(), c);
  out["restarting"] = true;
  restart = true;
  return {};
}

}  // namespace

const Profile& profile() { return g_profile; }

void customBegin() {
  Lock l;
  load(g_store, g_sd);
  bool changed = false;
  bool use_candidate = hwcfg::bootStep(g_store, lastResetWasCrash(), changed);
  // Without the stored "testing" mark a crash could not be rolled back.
  if (changed && !save(g_store)) use_candidate = false;
  g_trial_running = use_candidate;
  const hwcfg::RadioConfig& radio = use_candidate ? g_store.candidate : g_store.active;
  g_profile = makeProfile(radio, g_sd);
}

bool customCheckTrial(radio::Driver& drv, const radio::ProbeResult& probe) {
  using R = hwcfg::Reason;
  if (!g_trial_running) return false;
  R r = R::None;
  hwcfg::Found found = hwcfg::Found::Unknown;
  if (!probe.family_ok) {
    found = radio::identifyChip(profile());
    // "WrongChip" without a name: something answers that nobody recognises.
    r = (found != hwcfg::Found::Unknown || probe.spi_ok) ? R::WrongChip : R::NoResponse;
  } else if (!probe.write_readback_ok) {
    r = R::ReadbackFailed;
  } else {
    switch (drv.testWiring(radio::defaultProfile())) {
      case radio::WiringResult::Ok: break;
      case radio::WiringResult::ResetNoEffect: r = R::ResetNoEffect; break;
      case radio::WiringResult::BusyNoSignal: r = R::BusyNoSignal; break;
      case radio::WiringResult::IrqNoSignal: r = R::IrqNoSignal; break;
      case radio::WiringResult::ChipSetup: r = R::ChipSetup; break;
    }
  }
  Lock l;
  if (r == R::None) {
    g_trial_passed = true;
    api::serialLog("info", "hardware test passed (%s), confirmed after %lu s", profile().radio_family,
                   static_cast<unsigned long>(kStableMs / 1000));
    return false;
  }
  hwcfg::fail(g_store, r, found);
  api::serialLog("error", "hardware test failed: %s found=%s", hwcfg::toString(r), hwcfg::toString(found));
  // If the result cannot be stored the attempt counter still ends the trial.
  save(g_store);
  return true;
}

void customLoop(uint32_t uptime_ms) {
  if (!g_trial_passed || uptime_ms < kStableMs) return;
  Lock l;
  if (!g_trial_passed) return;
  g_trial_passed = false;
  hwcfg::Store s = g_store;
  hwcfg::commit(s);
  if (!save(s)) {
    api::serialLog("error", "hardware settings could not be confirmed (NVS write failed)");
    return;
  }
  g_store = s;
  g_trial_running = false;
  api::serialLog("info", "hardware settings confirmed");
}

bool customReserves(int pin) {
  Lock l;
  return radioUses(pin);
}

void customFillStatus(JsonObject o, bool with_gpio) {
  // GPIO overview for the setup page, same fields as in /display. The pins of
  // radio and SD card are not marked, the page shows both and compares them.
  if (with_gpio) {
    JsonArray g = o["gpio"].to<JsonArray>();
    for (int pin = 0; pin <= core::gpioMax(); ++pin) {
      const char* e_in = freePinCheck(pin, false, nullptr);
      if (e_in && strstr(e_in, "existiert")) continue;
      const char* e_out = freePinCheck(pin, true, nullptr);
      JsonObject x = g.add<JsonObject>();
      x["gpio"] = pin;
      x["input"] = e_in == nullptr;
      x["output"] = e_out == nullptr;
      if (e_out) x["reason"] = e_out;
      else if (const char* w = radioPinWarning(pin)) x["warning"] = w;
    }
  }
  hwcfg::Store s;
  bool passed;
  {
    Lock l;
    s = g_store;
    passed = g_trial_passed;
    fillSd(o["sd"].to<JsonObject>());
  }
  o["custom"] = true;
  o["board_profile"] = static_cast<const char*>(g_profile.id);
  o["configured"] = radioConfigured();
  fillConfig(o["active"].to<JsonObject>(), s.active);
  JsonObject t = o["test"].to<JsonObject>();
  t["state"] = hwcfg::toString(s.trial.phase);
  if (s.trial.phase == hwcfg::Phase::None) return;
  fillConfig(o["candidate"].to<JsonObject>(), s.candidate);
  if (s.trial.phase == hwcfg::Phase::Trying) {
    t["passed"] = passed;
    const uint32_t up = millis();
    t["confirmed_in_s"] = up < kStableMs ? (kStableMs - up + 999) / 1000 : 0;
  }
  if (s.trial.phase == hwcfg::Phase::Failed) {
    t["reason"] = hwcfg::toString(s.trial.reason);
    t["found"] = hwcfg::toString(s.trial.found);
    t["message"] = reasonText(s.trial, s.candidate.chip);
  }
}

void customFillBackup(JsonObject o) {
  Lock l;
  fillConfig(o["radio"].to<JsonObject>(), g_store.active);
  fillSd(o["sd"].to<JsonObject>());
}

HwResult customSet(JsonObjectConst in, JsonObject out, bool& restart) {
  Lock l;
  HwResult r;
  hwcfg::RadioConfig c = current();
  if (!in["chip"].isNull()) {
    hwcfg::Chip chip;
    if (!hwcfg::parseChip(in["chip"].as<const char*>(), chip)) return {"invalid_argument", "chip: SX1276, SX1262 oder CC1101"};
    c.chip = chip;
  }
  const struct {
    const char* key;
    int8_t* pin;
  } pins[] = {{"sck", &c.sck}, {"miso", &c.miso}, {"mosi", &c.mosi},       {"cs", &c.cs},     {"rst", &c.rst},
              {"irq", &c.irq}, {"busy", &c.busy}, {"tcxo_en", &c.tcxo_en}, {"rxen", &c.rxen}, {"txen", &c.txen}};
  for (JsonPairConst kv : in) {
    const char* key = kv.key().c_str();
    const JsonVariantConst v = kv.value();
    if (!strcmp(key, "chip")) continue;
    if (!strcmp(key, "tcxo_v")) {
      if (!v.is<float>() ||
          !hwcfg::tcxoCodeFromDecivolt(static_cast<int>(lroundf(v.as<float>() * 10.0f)), c.tcxo_code))
        return {"invalid_argument", "tcxo_v: 0 (Quarz), 1.7, 1.8, 2.2, 2.4, 2.7, 3.0 oder 3.3"};
      continue;
    }
    if (!strcmp(key, "dio2_rf_switch")) {
      if (!v.is<bool>()) return {"invalid_argument", "dio2_rf_switch: true oder false"};
      c.dio2_rf_switch = v.as<bool>() ? 1 : 0;
      continue;
    }
    bool known = false;
    for (const auto& p : pins) {
      if (strcmp(key, p.key) != 0) continue;
      known = true;
      if (!readPin(key, v, *p.pin, r)) return r;
    }
    if (!known) return unknownField(key);
  }
  hwcfg::clearUnused(c);
  return proposeAndSave(c, out, restart);
}

HwResult customTest(JsonObject out, bool& restart) {
  Lock l;
  if (current().chip == hwcfg::Chip::None) return {"conflict", "Noch kein Funkmodul eingerichtet"};
  return proposeAndSave(current(), out, restart);
}

HwResult customDiscard() {
  Lock l;
  hwcfg::Store s = g_store;
  if (!hwcfg::discard(s)) return {"conflict", "Kein gescheiterter Versuch vorhanden"};
  if (!save(s)) return {"storage_error", "Speichern im Flash fehlgeschlagen"};
  g_store = s;
  return {};
}

HwResult customReset(JsonObject out, bool& restart) {
  Lock l;
  const hwcfg::Store s;
  if (!save(s)) return {"storage_error", "Speichern im Flash fehlgeschlagen"};
  g_store = s;
  g_trial_passed = false;
  out["restarting"] = true;
  restart = true;
  return {};
}

HwResult customSetSd(JsonObjectConst in, JsonObject out, bool& restart) {
  Lock l;
  HwResult r;
  hwcfg::SdConfig c = g_sd;
  for (JsonPairConst kv : in) {
    const char* key = kv.key().c_str();
    int8_t* pin = !strcmp(key, "sck") ? &c.sck : !strcmp(key, "miso") ? &c.miso : !strcmp(key, "mosi") ? &c.mosi
                  : !strcmp(key, "cs") ? &c.cs : nullptr;
    if (pin == nullptr) return unknownField(key);
    if (!readPin(key, kv.value(), *pin, r)) return r;
  }
  const hwcfg::Problem p = hwcfg::validate(c, sdPinCheck, nullptr);
  if (!p.ok()) return {"validation_failed", problemText(p)};
  if (!saveSd(c)) return {"storage_error", "Speichern im Flash fehlgeschlagen"};
  g_sd = c;
  fillSd(out["sd"].to<JsonObject>());
  out["restarting"] = true;
  restart = true;
  return {};
}

}  // namespace board

#else  // fixed board profile

namespace board {
namespace {
constexpr HwResult kFixed = {"not_supported", "Nur in der Eigenbau-Firmware: Dieses Board hat feste Pins"};
}

void customBegin() {}
bool customCheckTrial(radio::Driver&, const radio::ProbeResult&) { return false; }
void customLoop(uint32_t) {}
bool customReserves(int) { return false; }
void customFillStatus(JsonObject o, bool) {
  o["custom"] = false;
  o["board_profile"] = profile().id;
  o["configured"] = true;
}
void customFillBackup(JsonObject) {}
HwResult customSet(JsonObjectConst, JsonObject, bool&) { return kFixed; }
HwResult customTest(JsonObject, bool&) { return kFixed; }
HwResult customDiscard() { return kFixed; }
HwResult customReset(JsonObject, bool&) { return kFixed; }
HwResult customSetSd(JsonObjectConst, JsonObject, bool&) { return kFixed; }

}  // namespace board

#endif
