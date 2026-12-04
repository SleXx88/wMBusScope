#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "radio/driver.h"

namespace core {

struct HwDiag {
  radio::ProbeResult radio;
  bool radio_probed = false;
  bool oled_present = false;
  uint8_t oled_addr = 0;
  bool oled_probed = false;
};

// Hardware inventory (PLAN_HARDWARE phase 1): recorded once at boot and once
// shortly after all services have started. Only detection, no behaviour
// depends on it yet. Written by the boot/loop task only; readers see aligned
// 32-bit values, heap_captured is set last.
struct HwInventory {
  const char* chip_model = "unknown";
  uint8_t chip_revision = 0;
  uint8_t cores = 0;
  uint16_t cpu_mhz = 0;
  uint32_t flash_size = 0;
  uint32_t psram_size = 0;
  // Byte-addressable heap (MALLOC_CAP_8BIT) after the services have started.
  uint32_t heap8_free = 0;
  uint32_t heap8_block = 0;
  uint32_t heap_captured_at_ms = 0;
  volatile bool heap_captured = false;
};
// Uptime after which the "after start" heap values are taken (WLAN, web
// server, MQTT and display are up by then on a normal boot).
constexpr uint32_t kInventoryHeapAfterMs = 30000;

void captureInventory(HwInventory& inv);      // static facts, at boot
void captureInventoryHeap(HwInventory& inv);  // once, after kInventoryHeapAfterMs
void fillInventory(JsonObject o, const HwInventory& inv);

void initBootId();
const char* bootId();
const char* resetReasonString();

// Fill JSON objects (no secrets are ever included).
void fillSystem(JsonObject o);
void fillHardware(JsonObject o, const HwDiag& d);

}  // namespace core
