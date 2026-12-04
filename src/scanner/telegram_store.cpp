#include "telegram_store.h"

#include <new>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "core/resource_plan.h"

namespace scanner {

const char* toString(DecodeStatus d) {
  switch (d) {
    case DecodeStatus::KeyRequired: return "key_required";
    case DecodeStatus::Unencrypted: return "unencrypted_not_decoded";
    case DecodeStatus::UnknownFormat: return "unknown_format";
    case DecodeStatus::Decoded: return "decoded";
    case DecodeStatus::DecryptionFailed: return "decryption_failed";
    case DecodeStatus::MethodUnsupported: return "encryption_method_not_supported";
    default: return "not_attempted";
  }
}

namespace {
// Heap, allocated once at boot: keeps the static DRAM segment (limited to
// ~124 KB on the ESP32 with Arduino) free for code that needs it.
TelegramRecord* g_ring = nullptr;
size_t g_cap = 0;  // allocated records (memory plan)
uint32_t g_next_seq = 1;  // seq 0 means "none"
size_t g_count = 0;
SemaphoreHandle_t g_mux = nullptr;
}  // namespace

void storeBegin() {
  g_mux = xSemaphoreCreateMutex();
  for (size_t n = core::resources().telegram_ring; n >= 8 && !g_ring; n /= 2) {
    if (void* p = core::planAlloc(n * sizeof(TelegramRecord))) {
      g_ring = static_cast<TelegramRecord*>(p);
      for (size_t i = 0; i < n; ++i) new (&g_ring[i]) TelegramRecord();
      g_cap = n;
    }
  }
}

size_t storeCapacity() { return g_cap; }

uint32_t storePush(TelegramRecord& rec) {
  if (!g_ring) return 0;
  xSemaphoreTake(g_mux, portMAX_DELAY);
  rec.seq = g_next_seq++;
  if (g_count == g_cap) counters().ring_overwrites.fetch_add(1, std::memory_order_relaxed);
  else g_count++;
  g_ring[rec.seq % g_cap] = rec;
  xSemaphoreGive(g_mux);
  return rec.seq;
}

void storeRange(uint32_t& oldest, uint32_t& newest) {
  xSemaphoreTake(g_mux, portMAX_DELAY);
  newest = g_next_seq - 1;
  oldest = g_count ? g_next_seq - static_cast<uint32_t>(g_count) : 0;
  xSemaphoreGive(g_mux);
}

size_t storeQuery(uint32_t after_seq, int meter_idx, TelegramRecord* out, size_t cap) {
  size_t n = 0;
  xSemaphoreTake(g_mux, portMAX_DELAY);
  const uint32_t newest = g_next_seq - 1;
  const uint32_t oldest = g_count ? g_next_seq - static_cast<uint32_t>(g_count) : 1;
  for (uint32_t s = (after_seq + 1 > oldest ? after_seq + 1 : oldest); s <= newest && n < cap; ++s) {
    const TelegramRecord& r = g_ring[s % g_cap];
    if (meter_idx >= 0 && r.meter_index != meter_idx) continue;
    out[n++] = r;
  }
  xSemaphoreGive(g_mux);
  return n;
}

bool storeGet(uint32_t seq, TelegramRecord& out) {
  bool ok = false;
  xSemaphoreTake(g_mux, portMAX_DELAY);
  const uint32_t newest = g_next_seq - 1;
  const uint32_t oldest = g_count ? g_next_seq - static_cast<uint32_t>(g_count) : 1;
  if (seq >= oldest && seq <= newest && seq != 0) {
    out = g_ring[seq % g_cap];
    ok = true;
  }
  xSemaphoreGive(g_mux);
  return ok;
}

}  // namespace scanner
