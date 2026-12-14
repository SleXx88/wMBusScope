#include "flash_wear.h"

#include <Arduino.h>
#include <esp_flash.h>
#include <esp_partition.h>
#include <string.h>

#include <atomic>

namespace core {
namespace {

struct Atomic {
  std::atomic<uint32_t> erases{0}, erase_kb{0}, writes{0}, write_bytes{0};
};
Atomic g_c[static_cast<size_t>(WearPart::Count)];

Atomic& slot(const esp_partition_t* p) {
  WearPart w = WearPart::Other;
  if (p && p->type == ESP_PARTITION_TYPE_DATA && p->subtype == ESP_PARTITION_SUBTYPE_DATA_NVS) w = WearPart::Nvs;
  else if (p && !strcmp(p->label, "spiffs")) w = WearPart::Nvs;  // second settings area (id_store.h)
  else if (p && !strcmp(p->label, "mslog")) w = WearPart::Log;
  return g_c[static_cast<size_t>(w)];
}

void countWrite(const esp_partition_t* p, size_t size) {
  Atomic& c = slot(p);
  c.writes.fetch_add(1, std::memory_order_relaxed);
  c.write_bytes.fetch_add(static_cast<uint32_t>(size), std::memory_order_relaxed);
}

void fillPart(JsonObject o, WearPart p) {
  const WearCounters c = flashWear(p);
  o["erases"] = c.erases;
  o["erase_kb"] = c.erase_kb;
  o["writes"] = c.writes;
  o["write_bytes"] = c.write_bytes;
}

}  // namespace

WearCounters flashWear(WearPart p) {
  const Atomic& a = g_c[static_cast<size_t>(p)];
  return {a.erases.load(std::memory_order_relaxed), a.erase_kb.load(std::memory_order_relaxed),
          a.writes.load(std::memory_order_relaxed), a.write_bytes.load(std::memory_order_relaxed)};
}

void fillFlashWear(JsonObject o) {
  o["uptime_s"] = static_cast<uint32_t>(millis() / 1000);
  static uint32_t chip_id = 0;  // JEDEC: manufacturer << 16 | type << 8 | capacity
  if (!chip_id && esp_flash_read_id(esp_flash_default_chip, &chip_id) != ESP_OK) chip_id = 0;
  if (chip_id) {
    char id[8];
    snprintf(id, sizeof(id), "%06lX", static_cast<unsigned long>(chip_id & 0xFFFFFF));
    o["flash_jedec_id"] = id;
  }
  JsonObject log = o["log"].to<JsonObject>();
  fillPart(log, WearPart::Log);
  if (const esp_partition_t* p =
          esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "mslog")) {
    log["blocks"] = p->size / 4096;
  }
  JsonObject nvs = o["nvs"].to<JsonObject>();
  fillPart(nvs, WearPart::Nvs);
  if (const esp_partition_t* p =
          esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, nullptr)) {
    nvs["blocks"] = p->size / 4096;
  }
  fillPart(o["other"].to<JsonObject>(), WearPart::Other);
}

}  // namespace core

// ---- linker wrappers (see build_flags: -Wl,--wrap=...) ----------------------------------
extern "C" {
esp_err_t __real_esp_partition_erase_range(const esp_partition_t* p, size_t off, size_t size);
esp_err_t __real_esp_partition_write(const esp_partition_t* p, size_t off, const void* src, size_t size);
esp_err_t __real_esp_partition_write_raw(const esp_partition_t* p, size_t off, const void* src, size_t size);

esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t* p, size_t off, size_t size) {
  auto& c = core::slot(p);
  c.erases.fetch_add(1, std::memory_order_relaxed);
  c.erase_kb.fetch_add(static_cast<uint32_t>(size / 1024), std::memory_order_relaxed);
  return __real_esp_partition_erase_range(p, off, size);
}

esp_err_t __wrap_esp_partition_write(const esp_partition_t* p, size_t off, const void* src, size_t size) {
  core::countWrite(p, size);
  return __real_esp_partition_write(p, off, src, size);
}

esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t* p, size_t off, const void* src, size_t size) {
  core::countWrite(p, size);
  return __real_esp_partition_write_raw(p, off, src, size);
}
}
