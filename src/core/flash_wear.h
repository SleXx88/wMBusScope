#pragma once
// Flash wear counters: every erase and write that goes through the ESP-IDF
// partition API (LittleFS, NVS, OTA) is counted per partition group since
// boot. Implemented with linker wrapping (-Wl,--wrap=esp_partition_*), so the
// numbers are the real flash operations, including the copy and metadata
// overhead of LittleFS, not an estimate from the logged bytes.

#include <ArduinoJson.h>
#include <stdint.h>

namespace core {

enum class WearPart : uint8_t { Log, Nvs, Other, Count };

struct WearCounters {
  uint32_t erases;       // erase calls
  uint32_t erase_kb;     // erased KB (one LittleFS block = 4 KB)
  uint32_t writes;       // write calls
  uint32_t write_bytes;  // programmed bytes
};

WearCounters flashWear(WearPart p);
// {"uptime_s", "log": {...,"blocks"}, "nvs": {...}, "other": {...}}
void fillFlashWear(JsonObject o);

}  // namespace core
