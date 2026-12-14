#include "resource_plan.h"

#include <esp_heap_caps.h>

namespace core {
namespace {

ResourcePlan g_plan;
bool g_planned = false;

// ESP.getPsramSize() reports the usable heap, a little less than the chip
// size (2 MB ESP32-S3R2 on the Heltec V4: 2 095 103 B). The psram tier needs
// ~300 KB, so any board with at least 1 MB usable PSRAM qualifies.
constexpr uint32_t kPsramTierMin = 1u * 1024u * 1024u;

template <typename T>
T clampTo(long v, long lo, long hi) {
  return static_cast<T>(v < lo ? lo : (v > hi ? hi : v));
}

}  // namespace

void planResources(const HwInventory& inv) {
  if (g_planned) return;
  ResourcePlan p;  // defaults == no_psram tier (T3 V1.6 values up to 0.9.2)
  if (inv.psram_size >= kPsramTierMin) {
    p.tier = "psram";
    p.use_psram = true;
    p.max_meters = kMaxMetersBound;  // ~2.4 KB each over all modules, mostly PSRAM
    p.max_devices = 1000;     // ~112 KB in PSRAM
    p.telegram_ring = 500;    // ~170 KB in PSRAM
    p.live_views = 4;
    p.telegrams_per_page = 32;
    p.devices_per_page = 50;
    p.json_in_flight = 8;
    p.web_min_block = 16 * 1024;
    p.web_min_free = 64 * 1024;
  }
  // Per-board overrides (build flags), clamped to bounds the code supports.
#ifdef MS_PLAN_MAX_METERS
  p.max_meters = clampTo<uint8_t>(MS_PLAN_MAX_METERS, 8, kMaxMetersBound);
  p.overridden = true;
#endif
#ifdef MS_PLAN_MAX_DEVICES
  p.max_devices = clampTo<uint16_t>(MS_PLAN_MAX_DEVICES, 16, 2000);
  p.overridden = true;
#endif
#ifdef MS_PLAN_TELEGRAM_RING
  p.telegram_ring = clampTo<uint16_t>(MS_PLAN_TELEGRAM_RING, 8, 1000);
  p.overridden = true;
#endif
#ifdef MS_PLAN_LIVE_VIEWS
  p.live_views = clampTo<uint8_t>(MS_PLAN_LIVE_VIEWS, 1, kMaxLiveViewsBound);
  p.overridden = true;
#endif
#ifdef MS_PLAN_TELEGRAMS_PER_PAGE
  p.telegrams_per_page = clampTo<uint8_t>(MS_PLAN_TELEGRAMS_PER_PAGE, 1, 64);
  p.overridden = true;
#endif
#ifdef MS_PLAN_DEVICES_PER_PAGE
  p.devices_per_page = clampTo<uint8_t>(MS_PLAN_DEVICES_PER_PAGE, 1, 100);
  p.overridden = true;
#endif
#ifdef MS_PLAN_JSON_IN_FLIGHT
  p.json_in_flight = clampTo<uint8_t>(MS_PLAN_JSON_IN_FLIGHT, 1, 16);
  p.overridden = true;
#endif
  g_plan = p;
  g_planned = true;
}

const ResourcePlan& resources() { return g_plan; }

void* planAlloc(size_t bytes) {
  if (g_plan.use_psram) {
    if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return p;
  }
  return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

uint32_t internalFree() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
uint32_t internalLargestBlock() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

void fillResourcePlan(JsonObject o) {
  const ResourcePlan& p = g_plan;
  o["tier"] = p.tier;
  o["source"] = p.overridden ? "auto+build_flags" : "auto";
  o["buffers_in_psram"] = p.use_psram;
  o["max_meters"] = p.max_meters;
  o["max_devices"] = p.max_devices;
  o["telegram_ring"] = p.telegram_ring;
  o["live_views"] = p.live_views;
  o["telegrams_per_page"] = p.telegrams_per_page;
  o["devices_per_page"] = p.devices_per_page;
  o["json_in_flight"] = p.json_in_flight;
  o["web_min_block"] = p.web_min_block;
  o["web_min_free"] = p.web_min_free;
#ifdef WS_MAX_QUEUED_MESSAGES
  o["ws_queue_per_client"] = WS_MAX_QUEUED_MESSAGES;  // build time (library constant)
#endif
}

}  // namespace core
