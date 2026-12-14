#pragma once
// Central memory plan (PLAN_HARDWARE phase 2).
//
// Computed exactly once at boot from the hardware inventory, before any
// module allocates its buffers. Modules read their sizes from here instead of
// scattered constexpr values. Buffers are reserved once at start with
// planAlloc() (PSRAM preferred when present), never in the radio path.
//
// Tiers:
//   no_psram   (no PSRAM or < 2 MB): exactly the values used up to 0.9.2 on
//              the T3 V1.6 (measured, see docs/dev/TEST_REPORT.md).
//   psram      (>= 2 MB PSRAM): larger lists and pages; not yet tested on
//              hardware (Heltec V4 pending).
// Each value can be overridden per board with a build flag (MS_PLAN_*),
// clamped to safe bounds; the source of the values is reported.

#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "core/system_info.h"

namespace core {

struct ResourcePlan {
  const char* tier = "no_psram";  // no_psram | psram
  bool overridden = false;        // at least one MS_PLAN_* build flag applied
  bool use_psram = false;         // buffers from planAlloc() go to PSRAM
  uint8_t max_meters = 8;         // own meters (whitelist, D72)
  uint16_t max_devices = 160;     // device list (discovery) capacity
  uint16_t telegram_ring = 24;    // own telegrams kept in RAM
  uint8_t live_views = 2;         // WebSocket live views at the same time
  uint8_t telegrams_per_page = 8; // GET /telegrams limit
  // GET /devices limit. 4 without PSRAM (D69): one page of 8 (4.9 KB JSON)
  // briefly took ~20 KB of byte heap (document, text, send buffer, TCP
  // buffers), down to 2.7 KB free on the T3 during a device search.
  uint8_t devices_per_page = 4;
  uint8_t json_in_flight = 3;     // JSON GET responses buffered at once
  uint32_t web_min_block = 4 * 1024;   // HTTP guard: largest free internal block
  uint32_t web_min_free = 12 * 1024;   // HTTP guard: free internal byte heap
};

// Upper bound for live views (size of the server's view list).
constexpr uint8_t kMaxLiveViewsBound = 6;
// Upper bound for own meters: the Modbus register map has 16 blocks and the
// settings memory (NVS, 20 KB) holds tariffs and keys for about as many.
constexpr uint8_t kMaxMetersBound = 16;

void planResources(const HwInventory& inv);  // once, early in setup()
const ResourcePlan& resources();

// Allocation for planned buffers: PSRAM when the plan says so, otherwise
// internal byte-addressable RAM. Returns nullptr on failure (never throws).
void* planAlloc(size_t bytes);

// Free internal byte-addressable heap (excludes PSRAM and IRAM): the limit
// for lwIP, TLS and web server buffers on every board.
uint32_t internalFree();
uint32_t internalLargestBlock();

// Report of the planned values (actual capacities: see api/capabilities).
void fillResourcePlan(JsonObject o);

}  // namespace core
