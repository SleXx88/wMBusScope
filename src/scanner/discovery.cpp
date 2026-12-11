#include "discovery.h"

#include <new>

#include <Arduino.h>
#include <Preferences.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdlib.h>
#include <string.h>

#include "core/resource_plan.h"

namespace scanner {

// 192 entries live on the heap: keep the entry at its 0.8.0 size.
static_assert(sizeof(DeviceEntry) <= 112, "DeviceEntry grew: check field order / padding");

namespace {
// Heap (PSRAM if present), allocated when a search starts (D69).
DeviceEntry* g_dev = nullptr;
size_t g_cap = 0;  // allocated entries (memory plan, fewer if allocation failed)
size_t g_count = 0;
uint32_t g_evicted = 0;
volatile uint8_t g_mode = 0;            // DiscoveryMode
volatile uint32_t g_scan_start_ms = 0;  // Scan
volatile uint32_t g_scan_ms = 0;
bool g_persisted_continuous = false;
SemaphoreHandle_t g_mux = nullptr;

struct Lock {
  Lock() { xSemaphoreTake(g_mux, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

bool sameAddress(const DeviceEntry& e, const wmbus::Header& h) {
  return e.m_field == h.m_field && memcmp(e.id_bcd, h.id_bcd, 4) == 0 && e.version == h.version &&
         e.device_type == h.device_type;
}

bool recordingAt(uint32_t now) {
  const auto m = static_cast<DiscoveryMode>(g_mode);
  if (m == DiscoveryMode::Continuous) return true;
  return m == DiscoveryMode::Scan && now - g_scan_start_ms < g_scan_ms;
}

// Allocates the table if needed (outside the lock: the processor may wait on it).
bool ensureTable() {
  {
    Lock l;
    if (g_dev) return true;
  }
  DeviceEntry* dev = nullptr;
  size_t cap = 0;
  // Halve on allocation failure rather than run without a list.
  for (size_t n = core::resources().max_devices; n >= 16 && !dev; n /= 2) {
    if (void* p = core::planAlloc(n * sizeof(DeviceEntry))) {
      dev = static_cast<DeviceEntry*>(p);
      for (size_t i = 0; i < n; ++i) new (&dev[i]) DeviceEntry();
      cap = n;
    }
  }
  if (!dev) return false;
  Lock l;
  if (g_dev) {  // allocated meanwhile by another caller
    free(dev);
    return true;
  }
  g_dev = dev;
  g_cap = cap;
  g_count = 0;
  g_evicted = 0;
  return true;
}

void persist(DiscoveryMode m) {
  const bool cont = m == DiscoveryMode::Continuous;
  if (cont == g_persisted_continuous) return;  // NVS only on change
  Preferences p;
  if (p.begin("ms_disc", false)) {
    p.putUChar("mode", cont ? 2 : 0);
    p.remove("on");  // setting before D69 (bool, default on)
    p.end();
  }
  g_persisted_continuous = cont;
}
}  // namespace

const char* toString(DiscoveryMode m) {
  switch (m) {
    case DiscoveryMode::Scan: return "scan";
    case DiscoveryMode::Continuous: return "continuous";
    default: return "off";
  }
}

void discoveryBegin() {
  g_mux = xSemaphoreCreateMutex();
  Preferences p;
  uint8_t m = 0;  // default off (D69); the old key "on" is ignored
  if (p.begin("ms_disc", true)) {
    m = p.getUChar("mode", 0);
    p.end();
  }
  g_persisted_continuous = m == 2;
  if (g_persisted_continuous) discoverySetMode(DiscoveryMode::Continuous, 0, false);
}

size_t discoveryCapacity() {
  Lock l;
  return g_dev ? g_cap : core::resources().max_devices;
}

bool discoverySetMode(DiscoveryMode mode, uint32_t scan_s, bool save) {
  if (mode != DiscoveryMode::Off && !ensureTable()) return false;
  {
    Lock l;
    if (mode == DiscoveryMode::Scan) {
      g_count = 0;  // a new search starts with an empty list
      g_evicted = 0;
      g_scan_start_ms = millis();
      g_scan_ms = scan_s * 1000UL;
    } else if (mode == DiscoveryMode::Off && static_cast<DiscoveryMode>(g_mode) == DiscoveryMode::Scan) {
      // stopping a search early: it ends now, the list stays
      g_scan_ms = millis() - g_scan_start_ms;
      mode = DiscoveryMode::Scan;
    }
    g_mode = static_cast<uint8_t>(mode);
  }
  if (save) persist(mode == DiscoveryMode::Continuous ? DiscoveryMode::Continuous : DiscoveryMode::Off);
  return true;
}

DiscoveryStatus discoveryStatus() {
  DiscoveryStatus s;
  Lock l;
  const uint32_t now = millis();
  s.mode = static_cast<DiscoveryMode>(g_mode);
  s.recording = recordingAt(now);
  s.allocated = g_dev != nullptr;
  if (s.mode == DiscoveryMode::Scan) {
    const uint32_t age = now - g_scan_start_ms;
    s.scan_duration_s = g_scan_ms / 1000UL;
    s.scan_age_s = age / 1000UL;
    s.scan_remaining_s = age < g_scan_ms ? (g_scan_ms - age + 999) / 1000UL : 0;
  }
  return s;
}

bool discoveryRecording() { return recordingAt(millis()); }
bool discoveryContinuous() { return g_persisted_continuous; }
bool discoveryEnabled() { return discoveryRecording(); }

void discoveryRecord(const wmbus::Header& h, uint32_t now, int16_t rssi, uint8_t mode, uint8_t format, bool crc_ok,
                     const ValueSnapshot* value, uint8_t security, uint8_t driver) {
  if (!h.valid) return;
  Lock l;
  if (!g_dev || !recordingAt(now)) return;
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
  if (g_dev && !recordingAt(millis())) {  // no search running: give the memory back
    free(g_dev);
    g_dev = nullptr;
    g_cap = 0;
    if (static_cast<DiscoveryMode>(g_mode) == DiscoveryMode::Scan) g_mode = static_cast<uint8_t>(DiscoveryMode::Off);
  }
}

}  // namespace scanner
