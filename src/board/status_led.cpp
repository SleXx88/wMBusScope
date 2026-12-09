#include "status_led.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <string.h>
#include <time.h>

#include "board_profile.h"
#include "core/gpio_check.h"
#include "display/oled.h"
#include "network/net_manager.h"
#include "scanner/radio_task.h"
#include "scanner/rx_types.h"

namespace led {

namespace {

constexpr const char* kNs = "ms_led";
constexpr uint8_t kCfgVersion = 1;
constexpr int8_t kBoardPin = -2;  // gpio setting: use the board profile's LED
constexpr uint8_t kChannel = 6;   // LEDC channel (not used elsewhere)
constexpr uint32_t kLocateMs = 15000;
constexpr uint32_t kWlanLostAfterMs = 30000;

struct Config {
  uint8_t version = kCfgVersion;
  bool enabled = true;
  int8_t gpio = kBoardPin;   // kBoardPin, -1 (none) or a GPIO
  bool active_low = false;   // custom pin only; board LEDs: profile led_active_low
  uint8_t brightness = 40;   // percent 1..100
  bool own_telegram = true;
  bool activity = false;
  bool warnings = true;
  bool heartbeat = false;
  bool night_off = false;
  uint16_t night_from = 22 * 60, night_to = 6 * 60;  // minutes of local time
};

SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(g_mux, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};
Config g_cfg;
uint32_t g_cfg_gen = 1;
bool g_safe = false;
volatile uint32_t g_locate_until = 0;
volatile int8_t g_pin_now = -1;

struct Status {
  const char* state = "starting";
  const char* pattern = "idle";
  int8_t pin = -1;
  uint8_t level = 0;  // percent
  uint32_t flashes = 0;
};
Status g_st;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void loadConfig(Config& c) {
  c = Config{};
  Preferences p;
  if (!p.begin(kNs, true)) return;
  Config t;
  const size_t n = p.getBytes("cfg", &t, sizeof(t));
  p.end();
  if (n == sizeof(t) && t.version == kCfgVersion) c = t;
}

bool saveConfig(const Config& c) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("cfg", &c, sizeof(c)) == sizeof(c);
  p.end();
  return ok;
}

int8_t effectivePin(const Config& c) { return c.gpio == kBoardPin ? board::profile().led : c.gpio; }
bool effectiveActiveLow(const Config& c) { return c.gpio == kBoardPin ? board::profile().led_active_low : c.active_low; }

bool nightNow(const Config& c) {
  if (!c.night_off || c.night_from == c.night_to) return false;
  struct tm t;
  if (!net::localTime(t)) return false;  // no time: no night mode
  const uint16_t m = static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min);
  return c.night_from < c.night_to ? (m >= c.night_from && m < c.night_to) : (m >= c.night_from || m < c.night_to);
}

// Blink helpers: true while "on" within a repeating period.
inline bool pulse(uint32_t t, uint32_t period, uint32_t on) { return (t % period) < on; }
// n flashes of `on` ms, `gap` ms apart, at the start of each period
bool flashes(uint32_t t, uint32_t period, uint8_t n, uint32_t on, uint32_t gap) {
  const uint32_t ph = t % period;
  for (uint8_t i = 0; i < n; ++i) {
    const uint32_t s = i * (on + gap);
    if (ph >= s && ph < s + on) return true;
  }
  return false;
}

// ---- task -------------------------------------------------------------------------
Config g_tc;
uint32_t g_tc_gen = 0;
int8_t g_pin = -1;
bool g_low = false;
uint8_t g_duty = 0xFF;  // last written duty (0xFF = unknown)

void release() {
  if (g_pin >= 0) {
    ledcWrite(kChannel, 0);
    ledcDetachPin(g_pin);
    pinMode(g_pin, INPUT);
  }
  g_pin = -1;
  g_duty = 0xFF;
  g_pin_now = -1;
}

void attach() {
  release();
  const int8_t p = effectivePin(g_tc);
  // Also attached while switched off: "find device" works in any case.
  if (p < 0 || core::gpioProblem(p, true)) return;
  g_low = effectiveActiveLow(g_tc);
  ledcSetup(kChannel, 5000, 8);
  ledcAttachPin(p, kChannel);
  g_pin = p;
  g_pin_now = p;
}

void write(uint8_t percent) {
  if (g_pin < 0) return;
  // perceived brightness ~ square of the duty
  uint32_t d = (static_cast<uint32_t>(percent) * percent * 255 + 5000) / 10000;
  if (percent && d == 0) d = 1;
  if (g_low) d = 255 - d;
  if (d == g_duty) return;
  g_duty = static_cast<uint8_t>(d);
  ledcWrite(kChannel, d);
}

// ---- timing (0.9.15) ------------------------------------------------------------------
// No own task: the 10 ms pattern runs as esp_timer callback (shared esp_timer
// task, no extra stack), the slow part (states, config, night) in loopOnce()
// on the Arduino loop task. Saves the 2.5 KB task stack on boards without PSRAM.
// The callback runs in the esp_timer task (priority 22, above the radio task)
// but only reads counters and writes the PWM duty: a few microseconds.
esp_timer_handle_t g_timer = nullptr;
portMUX_TYPE g_spin = portMUX_INITIALIZER_UNLOCKED;  // g_st
// written by loopOnce() only, read by the timer
volatile bool g_setup = false, g_night = false;
volatile uint8_t g_rs = 0;  // scanner::RadioState
volatile uint32_t g_wlan_lost_since = 0;
// timer-only state
uint32_t g_own_seen = 0, g_ok_seen = 0, g_flash_until = 0, g_flicker_until = 0, g_flash_count = 0;

void fastTick(void*) {
  const uint32_t now = nowMs();
  auto& c = scanner::counters();
  // Events from the counters (never a hook in the receive path).
  const uint32_t own = c.own_frames.load(), ok = c.crc_ok.load();
  if (own != g_own_seen) {
    g_own_seen = own;
    g_flash_until = now + 120;
    g_flash_count++;
  }
  if (ok != g_ok_seen) {
    g_ok_seen = ok;
    g_flicker_until = now + 25;
  }
  const bool night = g_night;
  const auto rs = static_cast<scanner::RadioState>(g_rs);
  // Base pattern (warnings), highest priority first.
  const uint8_t b = g_tc.brightness;
  const char* pattern = "idle";
  uint8_t level = 0;
  if (static_cast<int32_t>(g_locate_until - now) > 0) {
    pattern = "locate";
    level = pulse(now, 250, 125) ? 100 : 0;
  } else if (!g_tc.enabled || g_pin < 0 || night) {
    pattern = night ? "night" : "off";
  } else {
    if (g_tc.warnings) {
      if (g_safe) {
        pattern = "safe_mode";
        level = flashes(now, 2000, 3, 120, 120) ? b : 0;
      } else if (rs == scanner::RadioState::Error) {
        pattern = "radio_error";
        level = pulse(now, 500, 250) ? b : 0;
      } else if (g_setup) {
        pattern = "setup";
        level = pulse(now, 2000, 1000) ? b : 0;
      } else if (g_wlan_lost_since && now - g_wlan_lost_since >= kWlanLostAfterMs) {
        pattern = "wlan_lost";
        level = flashes(now, 3000, 2, 100, 150) ? b : 0;
      } else if (rs == scanner::RadioState::Stopped) {
        pattern = "stopped";
        level = pulse(now, 4000, 400) ? b : 0;
      }
    }
    if (!strcmp(pattern, "idle") && g_tc.heartbeat && pulse(now, 5000, 40)) level = b / 2 ? b / 2 : 1;
    // Events on top of the base pattern.
    if (g_tc.activity && static_cast<int32_t>(g_flicker_until - now) > 0) {
      const uint8_t f = b / 4 ? b / 4 : 1;
      if (f > level) level = f;
    }
    if (g_tc.own_telegram && static_cast<int32_t>(g_flash_until - now) > 0) level = b;
  }
  write(level);
  portENTER_CRITICAL(&g_spin);
  g_st.state = !g_tc.enabled ? "disabled" : g_pin < 0 ? "no_hardware" : night ? "night" : level ? "on" : "off";
  g_st.pattern = pattern;
  g_st.pin = g_pin;
  g_st.level = level;
  g_st.flashes = g_flash_count;
  portEXIT_CRITICAL(&g_spin);
}

uint32_t g_slow_at = 0;

bool parseHm(const char* s, uint16_t& out) {
  if (!s || strlen(s) != 5 || s[2] != ':') return false;
  if (s[0] < '0' || s[0] > '2' || s[1] < '0' || s[1] > '9' || s[3] < '0' || s[3] > '5' || s[4] < '0' || s[4] > '9')
    return false;
  const int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');
  if (h > 23) return false;
  out = static_cast<uint16_t>(h * 60 + m);
  return true;
}

Result fail(const char* code, const char* msg) { return {code, msg}; }

}  // namespace

void begin(bool safe_mode) {
  if (!g_mux) g_mux = xSemaphoreCreateMutex();
  g_safe = safe_mode;
  Config c;
  loadConfig(c);
  {
    Lock l;
    g_cfg = c;
    g_cfg_gen++;
  }
  auto& cnt = scanner::counters();
  g_own_seen = cnt.own_frames.load();
  g_ok_seen = cnt.crc_ok.load();
  loopOnce();  // config, pin and states before the first tick
  esp_timer_create_args_t a = {};
  a.callback = fastTick;
  a.name = "led";
  if (esp_timer_create(&a, &g_timer) == ESP_OK) esp_timer_start_periodic(g_timer, 10000);
}

void loopOnce() {
  if (!g_mux) return;
  const uint32_t now = nowMs();
  uint32_t gen;
  Config next;
  {
    Lock l;
    gen = g_cfg_gen;
    next = g_cfg;
  }
  if (gen != g_tc_gen) {  // apply a new configuration with the timer stopped
    if (g_timer) {
      esp_timer_stop(g_timer);
      vTaskDelay(pdMS_TO_TICKS(2));  // let a running callback finish
    }
    g_tc = next;
    g_tc_gen = gen;
    attach();
    if (g_timer) esp_timer_start_periodic(g_timer, 10000);
  }
  if (g_slow_at && now - g_slow_at < 150) return;  // loop runs every ~200 ms
  g_slow_at = now ? now : 1;
  const bool wlan_lost = !g_safe && net::staWanted() && !net::staConnected();
  if (!wlan_lost) g_wlan_lost_since = 0;
  else if (!g_wlan_lost_since) g_wlan_lost_since = now ? now : 1;
  bool setup = false;
  if (!g_safe) {
    char a[32], s2[48];
    net::shortStatus(a, sizeof(a), s2, sizeof(s2), setup);
  }
  g_setup = setup;
  g_rs = static_cast<uint8_t>(scanner::radioStatus().state);
  g_night = nightNow(g_tc);
}

int pin() { return g_pin_now; }

const char* stateString() {
  if (!g_mux) return "disabled";
  portENTER_CRITICAL(&g_spin);
  const char* st = g_st.state;
  portEXIT_CRITICAL(&g_spin);
  return st;
}

void fillStatus(JsonObject o) {
  Config c;
  Status s;
  if (g_mux) {  // not started yet (boot window, safe mode): default config
    Lock l;
    c = g_cfg;
  }
  portENTER_CRITICAL(&g_spin);
  s = g_st;
  portEXIT_CRITICAL(&g_spin);
  o["state"] = s.state;
  o["pattern"] = s.pattern;
  o["level_percent"] = s.level;
  o["own_flashes"] = s.flashes;
  o["gpio_active"] = s.pin;
  JsonObject hw = o["hardware"].to<JsonObject>();
  hw["board_led_gpio"] = board::profile().led;
  const int32_t rem = static_cast<int32_t>(g_locate_until - nowMs());
  o["locate_remaining_s"] = rem > 0 ? (rem + 999) / 1000 : 0;
  JsonObject k = o["config"].to<JsonObject>();
  k["enabled"] = c.enabled;
  if (c.gpio == kBoardPin) k["gpio"] = "board";
  else k["gpio"] = c.gpio;
  k["active_low"] = c.active_low;
  k["brightness"] = c.brightness;
  k["own_telegram"] = c.own_telegram;
  k["activity"] = c.activity;
  k["warnings"] = c.warnings;
  k["heartbeat"] = c.heartbeat;
  k["night_off"] = c.night_off;
  char hm[8];
  snprintf(hm, sizeof(hm), "%02u:%02u", c.night_from / 60, c.night_from % 60);
  k["night_from"] = hm;
  snprintf(hm, sizeof(hm), "%02u:%02u", c.night_to / 60, c.night_to % 60);
  k["night_to"] = hm;
}

Result applyConfig(JsonObjectConst in) {
  if (!g_mux) return fail("unavailable", "LED-Modul nicht gestartet");
  Config c;
  {
    Lock l;
    c = g_cfg;
  }
  if (in["enabled"].is<bool>()) c.enabled = in["enabled"];
  if (!in["gpio"].isNull()) {
    if (in["gpio"].is<const char*>()) {
      if (strcmp(in["gpio"].as<const char*>(), "board") != 0) return fail("invalid_argument", "gpio: \"board\", -1 oder eine GPIO-Nummer");
      c.gpio = kBoardPin;
    } else {
      const int v = in["gpio"].as<int>();
      if (v < -1 || v > core::gpioMax()) return fail("invalid_argument", "gpio: \"board\", -1 oder eine GPIO-Nummer");
      c.gpio = static_cast<int8_t>(v);
    }
  }
  if (in["active_low"].is<bool>()) c.active_low = in["active_low"];
  if (!in["brightness"].isNull()) {
    const int v = in["brightness"].as<int>();
    if (v < 1 || v > 100) return fail("invalid_argument", "brightness: 1–100 (%)");
    c.brightness = static_cast<uint8_t>(v);
  }
  if (in["own_telegram"].is<bool>()) c.own_telegram = in["own_telegram"];
  if (in["activity"].is<bool>()) c.activity = in["activity"];
  if (in["warnings"].is<bool>()) c.warnings = in["warnings"];
  if (in["heartbeat"].is<bool>()) c.heartbeat = in["heartbeat"];
  if (in["night_off"].is<bool>()) c.night_off = in["night_off"];
  if (in["night_from"].is<const char*>() && !parseHm(in["night_from"], c.night_from))
    return fail("invalid_argument", "night_from: HH:MM");
  if (in["night_to"].is<const char*>() && !parseHm(in["night_to"], c.night_to))
    return fail("invalid_argument", "night_to: HH:MM");
  if (c.gpio >= 0) {
    static char msg[112];
    if (const char* e = core::gpioProblem(c.gpio, true)) {
      snprintf(msg, sizeof(msg), "LED (GPIO %d): %s", c.gpio, e);
      return fail("invalid_argument", msg);
    }
    if (display::usesPin(c.gpio)) return fail("invalid_argument", "LED: GPIO wird vom Display oder dessen Taste verwendet");
  }
  if (!saveConfig(c)) return fail("storage_error", "Speichern im Flash fehlgeschlagen");
  Lock l;
  g_cfg = c;
  g_cfg_gen++;
  return {};
}

Result action(const char* a) {
  if (!g_mux) return fail("unavailable", "LED-Modul nicht gestartet");
  if (a && !strcmp(a, "locate")) {
    g_locate_until = nowMs() + kLocateMs;
    return {};
  }
  if (a && !strcmp(a, "stop")) {
    g_locate_until = nowMs();
    return {};
  }
  return fail("invalid_argument", "action: locate oder stop");
}

}  // namespace led
