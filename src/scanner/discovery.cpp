#include "discovery.h"

#include <new>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

#include "core/resource_plan.h"

namespace scanner {

// 192 entries live on the heap: keep the entry at its 0.8.0 size.
static_assert(sizeof(DeviceEntry) <= 112, "DeviceEntry grew: check field order / padding");

namespace {
// Heap, allocated once at boot (static DRAM segment is nearly full).
DeviceEntry* g_dev = nullptr;
size_t g_cap = 0;  // allocated entries (memory plan, fewer if allocation failed)
size_t g_count = 0;
uint32_t g_evicted = 0;
bool g_enabled = true;
SemaphoreHandle_t g_mux = nullptr;

struct Lock {
  Lock() { xSemaphoreTake(g_mux, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

bool sameAddress(const DeviceEntry& e, const wmbus::Header& h) {
  return e.m_field == h.m_field && memcmp(e.id_bcd, h.id_bcd, 4) == 0 && e.version == h.version &&
         e.device_type == h.device_type;
}
}  // namespace

void discoveryBegin() {
  g_mux = xSemaphoreCreateMutex();
  // Once at boot; halve on allocation failure rather than run without a list.
  for (size_t n = core::resources().max_devices; n >= 16 && !g_dev; n /= 2) {
    if (void* p = core::planAlloc(n * sizeof(DeviceEntry))) {
      g_dev = static_cast<DeviceEntry*>(p);
      for (size_t i = 0; i < n; ++i) new (&g_dev[i]) DeviceEntry();
      g_cap = n;
    }
  }
}
size_t discoveryCapacity() { return g_cap; }
void discoverySetEnabled(bool on) {
  Lock l;
  g_enabled = on;
  if (!on) g_count = 0;  // switching off also forgets the table
}
bool discoveryEnabled() { return g_enabled; }

void discoveryRecord(const wmbus::Header& h, uint32_t now, int16_t rssi, uint8_t mode, uint8_t format, bool crc_ok,
                     const ValueSnapshot* value, uint8_t security, uint8_t driver) {
  if (!h.valid) return;
  Lock l;
  if (!g_enabled || !g_dev) return;
  DeviceEntry* e = nullptr;
  for (size_t i = 0; i < g_count; ++i)
    if (sameAddress(g_dev[i], h)) { e = &g_dev[i]; break; }
  if (e == nullptr) {
    if (g_count < g_cap) {
      e = &g_dev[g_count++];
    } else {  // evict least recently seen
      size_t lru = 0;
      for (size_t i = 1; i < g_count; ++i)
        if (static_cast<int32_t>(g_dev[i].last_ms - g_dev[lru].last_ms) < 0) lru = i;
      e = &g_dev[lru];
      g_evicted++;
    }
    *e = DeviceEntry{};
    e->m_field = h.m_field;
    memcpy(e->id_bcd, h.id_bcd, 4);
    e->version = h.version;
    e->device_type = h.device_type;
    e->ident_m = h.m_field & 0x7FFF;
    e->ident_version = h.version;
    e->ident_type = h.device_type;
    e->first_ms = now;
    e->security = 5;  // wmbus::Security::Unknown until a CRC-valid frame arrives
    e->rssi_min_x2 = rssi;
    e->rssi_max_x2 = rssi;
  } else {
    const uint32_t iv = now - e->last_ms;
    e->iv_last_ms = iv;
    // Ignore repeats < 1 s (some meters send the same frame twice).
    if (iv >= 1000 && (e->iv_min_ms == 0 || iv < e->iv_min_ms)) e->iv_min_ms = iv;
  }
  e->last_ms = now;
  e->count++;
  if (!crc_ok) e->crc_fail++;
  e->c_field = h.c_field;
  e->ci = h.ci;
  e->has_tpl_ci = h.has_tpl_ci;
  e->tpl_ci = h.tpl_ci;
  e->ell = h.has_ell;
  if (crc_ok) {  // security fields only from fully valid frames
    e->security_mode = static_cast<int8_t>(h.security_mode);
    e->encrypted_blocks = static_cast<int8_t>(h.encrypted_blocks);
    e->security = security;
    e->driver = driver;
    e->ident_m = h.ident_m;
    e->ident_version = h.ident_version;
    e->ident_type = h.ident_type;
    e->has_status = h.tpl == wmbus::TplType::Short || h.tpl == wmbus::TplType::Long;
    if (e->has_status) e->tpl_status = h.status;
  } else if (e->count == 1) {
    e->security_mode = -1;
    e->encrypted_blocks = -1;
  }
  e->mode = mode;
  e->format = format;
  e->l_field = h.l_field;
  // Keep the last good value: a later telegram without value (or with CRC
  // error) must not erase it; its own status is still reported.
  if (value) {
    if (value->has_value || !e->value.has_value) e->value = *value;
    else e->value.status = value->status;
  }
  e->rssi_last_x2 = rssi;
  if (rssi < e->rssi_min_x2) e->rssi_min_x2 = rssi;
  if (rssi > e->rssi_max_x2) e->rssi_max_x2 = rssi;
}

bool discoveryFind(const char* id, const char* manufacturer, DeviceEntry& out) {
  Lock l;
  const DeviceEntry* best = nullptr;
  for (size_t i = 0; i < g_count; ++i) {
    const DeviceEntry& d = g_dev[i];
    char s[9];
    snprintf(s, sizeof(s), "%02X%02X%02X%02X", d.id_bcd[3], d.id_bcd[2], d.id_bcd[1], d.id_bcd[0]);
    if (strcmp(s, id) != 0) continue;
    if (manufacturer && *manufacturer) {
      char m[4];
      wmbus::decodeManufacturer(d.m_field, m);
      if (strcmp(m, manufacturer) != 0) continue;
    }
    if (!best || static_cast<int32_t>(d.last_ms - best->last_ms) > 0) best = &d;
  }
  if (!best) return false;
  out = *best;
  return true;
}

size_t discoverySnapshot(DeviceEntry* out, size_t offset, size_t cap, size_t& total, uint32_t& evicted) {
  Lock l;
  total = g_count;
  evicted = g_evicted;
  if (offset >= g_count) return 0;
  const size_t n = (g_count - offset) < cap ? (g_count - offset) : cap;
  memcpy(out, g_dev + offset, n * sizeof(DeviceEntry));
  return n;
}

void discoveryClear() {
  Lock l;
  g_count = 0;
  g_evicted = 0;
}

}  // namespace scanner
