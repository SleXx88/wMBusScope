#include "heap_watch.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

namespace heapwatch {
namespace {

constexpr uint32_t kDipThreshold = 8 * 1024;  // below: record
constexpr uint32_t kDipEnd = 10 * 1024;       // above again: dip over
constexpr int kRecent = 8;                    // activities kept
constexpr int kDips = 4;                      // dips kept

struct Act {
  uint32_t ms;
  const char* what;
};

struct Dip {
  uint32_t start_ms;
  uint32_t min_ms;
  uint32_t end_ms;  // 0 = still below the threshold
  uint32_t min_free;
  uint8_t json_in_flight;
  uint8_t ws_clients;
  Act recent[kRecent];  // oldest first, at the lowest sample
};

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Act g_ring[kRecent] = {};
uint8_t g_head = 0;  // next write position
volatile uint8_t g_json = 0, g_ws = 0;
Dip g_dips[kDips] = {};
uint8_t g_dip_count = 0;  // total dips seen (saturating 255)
uint8_t g_dip_next = 0;   // ring position of the next new dip
bool g_in_dip = false;
esp_timer_handle_t g_timer = nullptr;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void snapshot(Dip& d) {  // g_mux held
  for (int i = 0; i < kRecent; ++i) d.recent[i] = g_ring[(g_head + i) % kRecent];
  d.json_in_flight = g_json;
  d.ws_clients = g_ws;
}

void tick(void*) {
  const uint32_t f = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!g_in_dip && f >= kDipThreshold) return;
  const uint32_t t = nowMs();
  portENTER_CRITICAL(&g_mux);
  if (!g_in_dip) {
    g_in_dip = true;
    Dip& d = g_dips[g_dip_next];
    d = Dip{};
    d.start_ms = d.min_ms = t;
    d.min_free = f;
    snapshot(d);
    if (g_dip_count < 255) ++g_dip_count;
  } else {
    Dip& d = g_dips[(g_dip_next + kDips) % kDips];
    if (f < d.min_free) {
      d.min_free = f;
      d.min_ms = t;
      snapshot(d);
    }
    if (f >= kDipEnd) {
      d.end_ms = t;
      g_in_dip = false;
      g_dip_next = (g_dip_next + 1) % kDips;
    }
  }
  portEXIT_CRITICAL(&g_mux);
}

}  // namespace

void begin() {
  if (g_timer) return;
  esp_timer_create_args_t a = {};
  a.callback = tick;
  a.name = "heapwatch";
  if (esp_timer_create(&a, &g_timer) == ESP_OK) esp_timer_start_periodic(g_timer, 5000);
}

void note(const char* what) {
  const uint32_t t = nowMs();
  portENTER_CRITICAL(&g_mux);
  g_ring[g_head] = {t, what};
  g_head = (g_head + 1) % kRecent;
  portEXIT_CRITICAL(&g_mux);
}

void setJsonInFlight(uint8_t n) { g_json = n; }
void setWsClients(uint8_t n) { g_ws = n; }

void fill(JsonObject o) {
  Dip copy[kDips];
  uint8_t count, next;
  bool in_dip;
  portENTER_CRITICAL(&g_mux);
  memcpy(copy, g_dips, sizeof(copy));
  count = g_dip_count;
  next = g_dip_next;
  in_dip = g_in_dip;
  portEXIT_CRITICAL(&g_mux);
  o["threshold_bytes"] = kDipThreshold;
  o["dips_total"] = count;
  JsonArray arr = o["dips"].to<JsonArray>();
  const int n = count < kDips ? count : kDips;
  // newest first; while a dip is open it sits at next (not yet advanced)
  int pos = in_dip ? next : (next + kDips - 1) % kDips;
  for (int k = 0; k < n; ++k, pos = (pos + kDips - 1) % kDips) {
    const Dip& d = copy[pos];
    JsonObject j = arr.add<JsonObject>();
    j["start_ms"] = d.start_ms;
    j["min_ms"] = d.min_ms;
    if (d.end_ms) j["duration_ms"] = d.end_ms - d.start_ms;
    else j["duration_ms"] = nullptr;
    j["min_free"] = d.min_free;
    j["json_in_flight"] = d.json_in_flight;
    j["ws_clients"] = d.ws_clients;
    JsonArray r = j["recent"].to<JsonArray>();
    for (const Act& a : d.recent)
      if (a.what) {
        JsonObject e = r.add<JsonObject>();
        e["ms_before"] = static_cast<int32_t>(d.min_ms - a.ms);
        e["what"] = a.what;
      }
  }
}

}  // namespace heapwatch
