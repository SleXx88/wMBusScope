#include <atomic>
#include "meters.h"

#include "discovery.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#include <memory>
#include <new>

#include "core/id_store.h"
#include "core/resource_plan.h"

namespace scanner {

static_assert(core::kMaxMetersBound == kMaxMeters, "memory plan and whitelist bound");

bool normaliseMeterId(const char* in, char out[9]);

namespace {

// Persisted reading per own meter (independent of the config blob so that
// the frequent value writes never touch the whitelist entry).
constexpr uint8_t kValVersion = 1;
struct PersistValue {
  char id[9];
  char unit[8];
  uint8_t has_value, has_dt, dt_has_time, quantity;
  int8_t exp10;
  uint8_t dt_month, dt_day, dt_hour, dt_min;
  uint16_t dt_year;
  int64_t mantissa;
  int64_t utc_ms;
};
struct PersistBlob {  // blocks "v1" and "v2" like the whitelist (meter_list.h)
  uint8_t version;
  uint8_t count;
  PersistValue v[kMetersPerBlock];
};
static_assert(sizeof(PersistBlob) == 392, "stored layout");
bool g_val_dirty = false;
bool g_val_urgent = false;  // a meter got its first reading since boot (or a restored one changed)
std::atomic<uint32_t> g_gen{1};  // whitelist generation (add/remove/rename)
uint32_t g_last_persist_ms = 0;
bool g_persisted_once = false;
PersistBlob g_blob;  // static: avoids 400 bytes on the caller's stack
PersistBlob* g_blob2 = nullptr;  // meters 9 and up, only on boards that take them

// Allocated once in metersBegin() with g_cap entries (memory plan).
MeterEntry* g_meters = nullptr;
ExtrasSnapshot* g_extras = nullptr;   // parallel to g_meters (RAM only)
size_t g_cap = 0;
uint8_t g_keys[kMaxMeters][16];       // parallel to g_meters; valid if stats.key_set
constexpr const char* kKeyNs = "ms_keys";

void wipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}
size_t g_count = 0;
SemaphoreHandle_t g_mux = nullptr;

struct Lock {
  Lock() { xSemaphoreTake(g_mux, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

// First block before the second one: if the power fails in between after a
// removal, a meter is stored twice (skipped when loading), never lost. A board
// that takes only 8 meters does not touch a second block it finds.
bool save() {
  const auto at = [](size_t i) -> const MeterConfig& { return g_meters[i].cfg; };
  Preferences p;
  if (!p.begin("ms_meters", false)) return false;
  MeterBlock b = packMeterBlock(0, g_count, at);
  bool ok = p.putBytes("list", &b, sizeof(b)) == sizeof(b);
  if (ok && g_cap > kMetersPerBlock) {
    if (g_count > kMetersPerBlock) {
      b = packMeterBlock(1, g_count, at);
      ok = p.putBytes("list2", &b, sizeof(b)) == sizeof(b);
    } else if (p.isKey("list2")) {
      ok = p.remove("list2");
    }
  }
  p.end();
  return ok;
}

template <typename T>
T* planArray(size_t n) {
  void* p = core::planAlloc(n * sizeof(T));
  if (!p) return nullptr;
  T* a = static_cast<T*>(p);
  for (size_t i = 0; i < n; ++i) new (&a[i]) T();
  return a;
}

// Restores the readings of one stored block. Under no lock (boot only).
void restoreValues(const PersistBlob& blob, size_t stored_bytes);

int findLocked(const char* id) {
  for (size_t i = 0; i < g_count; ++i)
    if (strcmp(g_meters[i].cfg.id, id) == 0) return static_cast<int>(i);
  return -1;
}

// Measuring point records (D67): NVS "ms_point", key = current meter id, only
// for points that have changes, references, an offset or a key other than
// the meter id. Written on explicit user actions only.
constexpr const char* kPointNs = "ms_point";
constexpr uint8_t kPointVersion = 1;
struct PointBlob {
  uint8_t version;
  PointDetail d;
};
PointBlob g_pblob;  // the one work buffer of point records (~700 bytes), under g_mux only

bool trivialPoint(const PointDetail& d, const char* meter_id) {
  return !d.ram.n_changes && !d.ram.n_refs && !d.ram.offset_u && !strcmp(d.ram.id, meter_id);
}

void sanitize(PointDetail& d) {
  d.ram.id[8] = d.ram.prev_id[8] = 0;
  if (d.ram.n_changes > kMaxChanges) d.ram.n_changes = kMaxChanges;
  if (d.ram.n_refs > kMaxRefs) d.ram.n_refs = kMaxRefs;
  for (auto& c : d.changes) c.old_id[8] = c.new_id[8] = 0;
  for (auto& r : d.refs) r.meter_id[8] = 0;
}

// Under g_mux. False: no record (the defaults apply).
bool loadPoint(const char* meter_id, PointDetail& d) {
  const size_t n = core::idStoreGet(kPointNs, meter_id, &g_pblob, sizeof(g_pblob));
  if (n != sizeof(g_pblob) || g_pblob.version != kPointVersion) return false;
  d = g_pblob.d;
  sanitize(d);
  char t[9];
  if (!normaliseMeterId(d.ram.id, t)) return false;
  return true;
}

// Under g_mux. A trivial record is removed instead of stored.
bool savePoint(const char* meter_id, const PointDetail& d) {
  if (trivialPoint(d, meter_id)) {
    core::idStoreRemove(kPointNs, meter_id);
    return true;
  }
  if (&d != &g_pblob.d) g_pblob.d = d;  // callers mostly work in g_pblob.d itself
  g_pblob.version = kPointVersion;
  return core::idStorePut(kPointNs, meter_id, &g_pblob, sizeof(g_pblob));
}

void removePoint(const char* meter_id) { core::idStoreRemove(kPointNs, meter_id); }

// Device reading -> stats (value = device reading + offset of the point).
void setValue(MeterStats& s, const ValueSnapshot& v, const PointRam& pt) {
  s.value = v;
  s.dev_mantissa = v.mantissa;
  s.dev_exp10 = v.exp10;
  if (v.has_value) addMicro(s.value.mantissa, s.value.exp10, pt.offset_u);
}
void reapplyOffset(MeterEntry& e) {
  if (!e.stats.value.has_value) return;
  e.stats.value.mantissa = e.stats.dev_mantissa;
  e.stats.value.exp10 = e.stats.dev_exp10;
  addMicro(e.stats.value.mantissa, e.stats.value.exp10, e.point.offset_u);
  e.stats.updates++;
}

// Index by current meter id first, then by point id. Under g_mux.
int findAnyLocked(const char* id) {
  const int i = findLocked(id);
  if (i >= 0) return i;
  for (size_t k = 0; k < g_count; ++k)
    if (!strcmp(g_meters[k].point.id, id)) return static_cast<int>(k);
  return -1;
}

// Record of entry i: stored one or the defaults. Under g_mux.
void detailOf(size_t i, PointDetail& d) {
  if (!loadPoint(g_meters[i].cfg.id, d)) d = PointDetail{};
  d.ram = g_meters[i].point;  // RAM is authoritative
}

// New physical meter on entry i: statistics, extras and value start fresh.
void freshMeter(size_t i) {
  g_meters[i].stats = MeterStats{};
  g_extras[i] = ExtrasSnapshot{};
  g_val_dirty = true;
}



}  // namespace

const char* toString(MeterResult r) {
  switch (r) {
    case MeterResult::Ok: return "ok";
    case MeterResult::Invalid: return "invalid";
    case MeterResult::Exists: return "exists";
    case MeterResult::Full: return "full";
    case MeterResult::NotFound: return "not_found";
    case MeterResult::StorageError: return "storage_error";
  }
  return "unknown";
}

// UTF-8 validation (names come from browsers/CLIs; invalid bytes would make
// every JSON response invalid – seen 2026-12-01 with a Latin-1 shell).
static bool utf8Valid(const char* s) {
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
  while (*p) {
    int n = 0;
    if (*p < 0x80) n = 0;
    else if ((*p & 0xE0) == 0xC0 && *p >= 0xC2) n = 1;
    else if ((*p & 0xF0) == 0xE0) n = 2;
    else if ((*p & 0xF8) == 0xF0 && *p <= 0xF4) n = 3;
    else return false;
    ++p;
    for (int i = 0; i < n; ++i, ++p)
      if ((*p & 0xC0) != 0x80) return false;
  }
  return true;
}

// Copy at most cap-1 bytes without cutting a multi-byte character.
static void utf8Copy(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;  // back to a lead byte
  }
  memcpy(dst, src, n);
  dst[n] = 0;
}

bool normaliseMeterId(const char* in, char out[9]) {
  if (in == nullptr || strlen(in) != 8) return false;
  for (int i = 0; i < 8; ++i) {
    char c = in[i];
    if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 32);
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return false;
    out[i] = c;
  }
  out[8] = 0;
  return true;
}

size_t metersCapacity() { return g_cap; }

MeterEntry* metersSnapshotBuffer() { return g_cap ? planArray<MeterEntry>(g_cap) : nullptr; }

void metersBegin() {
  g_mux = xSemaphoreCreateMutex();
  const size_t want = core::resources().max_meters;
  g_meters = planArray<MeterEntry>(want);
  g_extras = planArray<ExtrasSnapshot>(want);
  if (!g_meters || !g_extras) return;  // cannot happen this early at boot; the list stays empty
  g_cap = want;
  if (g_cap > kMetersPerBlock) g_blob2 = planArray<PersistBlob>(1);
  Preferences p;
  if (!p.begin("ms_meters", true)) return;  // namespace absent on first boot
  std::unique_ptr<MeterConfig[]> cfg(new (std::nothrow) MeterConfig[g_cap]);
  size_t total = 0;
  for (const char* key : {"list", "list2"}) {
    MeterBlock b{};
    const size_t n = p.isKey(key) ? p.getBytes(key, &b, sizeof(b)) : 0;
    if (cfg && validMeterBlock(b, n)) total = appendMeterBlock(b, cfg.get(), total, g_cap);
  }
  p.end();
  for (size_t i = 0; i < total; ++i) {
    char id[9];
    if (!normaliseMeterId(cfg[i].id, id)) continue;  // drop corrupt entries
    g_meters[g_count].cfg = cfg[i];
    g_meters[g_count].stats = MeterStats{};
    g_extras[g_count] = ExtrasSnapshot{};
    // measuring point (D67): stored record, else point id = meter id
    PointDetail& d = g_pblob.d;
    if (loadPoint(g_meters[g_count].cfg.id, d)) g_meters[g_count].point = d.ram;
    else memcpy(g_meters[g_count].point.id, g_meters[g_count].cfg.id, 9);
    g_count++;
  }
  // AES keys (NVS key = meter id). Absent namespace = no keys.
  for (size_t i = 0; i < g_count; ++i)
    g_meters[i].stats.key_set = core::idStoreGet(kKeyNs, g_meters[i].cfg.id, g_keys[i], 16) == 16;
  // Restore the last persisted readings.
  Preferences pv;
  if (!pv.begin("ms_mval", true)) return;
  // second block first: the first one wins if a meter is in both
  if (g_cap > kMetersPerBlock && pv.isKey("v2")) {
    const size_t n2 = pv.getBytes("v2", &g_blob, sizeof(g_blob));
    restoreValues(g_blob, n2);
  }
  const size_t nv = pv.isKey("v1") ? pv.getBytes("v1", &g_blob, sizeof(g_blob)) : 0;
  pv.end();
  restoreValues(g_blob, nv);
}

namespace {
void restoreValues(const PersistBlob& blob, size_t stored_bytes) {
  if (stored_bytes != sizeof(blob) || blob.version != kValVersion || blob.count > kMetersPerBlock) return;
  for (size_t k = 0; k < blob.count; ++k) {
    const PersistValue& pvv = blob.v[k];
    if (!pvv.has_value) continue;
    for (size_t i = 0; i < g_count; ++i) {
      if (strncmp(g_meters[i].cfg.id, pvv.id, 8) != 0) continue;
      ValueSnapshot& v = g_meters[i].stats.value;
      v = ValueSnapshot{};
      v.has_value = true;
      v.restored = true;
      v.status = 0;  // DecodeResult::Ok
      v.mantissa = pvv.mantissa;
      v.exp10 = pvv.exp10;
      v.quantity = pvv.quantity;
      memcpy(v.unit, pvv.unit, sizeof(v.unit));
      v.unit[sizeof(v.unit) - 1] = 0;
      v.utc_ms = pvv.utc_ms;
      v.has_dt = pvv.has_dt;
      v.dt_has_time = pvv.dt_has_time;
      v.dt_year = pvv.dt_year;
      v.dt_month = pvv.dt_month;
      v.dt_day = pvv.dt_day;
      v.dt_hour = pvv.dt_hour;
      v.dt_min = pvv.dt_min;
      const ValueSnapshot dev = v;  // persisted: the device reading
      setValue(g_meters[i].stats, dev, g_meters[i].point);
    }
  }
}
}  // namespace

bool metersPersistIfDue(bool force) {
  const uint32_t now = millis();
  bool second = false;
  {
    Lock l;
    if (!g_val_dirty) return false;
    if (!force && !g_val_urgent && g_persisted_once && now - g_last_persist_ms < kPersistIntervalMs) return false;
    g_val_urgent = false;
    g_blob = PersistBlob{};
    g_blob.version = kValVersion;
    second = g_blob2 && g_count > kMetersPerBlock;
    if (g_blob2) {
      *g_blob2 = PersistBlob{};
      g_blob2->version = kValVersion;
    }
    for (size_t i = 0; i < g_count; ++i) {
      const ValueSnapshot& v = g_meters[i].stats.value;
      if (i >= kMetersPerBlock && !second) break;
      PersistBlob& blob = i < kMetersPerBlock ? g_blob : *g_blob2;
      PersistValue& o = blob.v[blob.count++];
      memcpy(o.id, g_meters[i].cfg.id, sizeof(o.id));
      o.has_value = v.has_value;
      if (!v.has_value) continue;
      memcpy(o.unit, v.unit, sizeof(o.unit));
      o.mantissa = g_meters[i].stats.dev_mantissa;  // device reading (D67)
      o.exp10 = g_meters[i].stats.dev_exp10;
      o.quantity = v.quantity;
      o.utc_ms = v.utc_ms;
      o.has_dt = v.has_dt;
      o.dt_has_time = v.dt_has_time;
      o.dt_year = v.dt_year;
      o.dt_month = v.dt_month;
      o.dt_day = v.dt_day;
      o.dt_hour = v.dt_hour;
      o.dt_min = v.dt_min;
    }
    g_val_dirty = false;
  }
  // Flash write outside the lock (readers must not wait for it).
  const uint32_t t0 = micros();
  Preferences p;
  bool ok = p.begin("ms_mval", false);
  if (ok) {
    ok = p.putBytes("v1", &g_blob, sizeof(g_blob)) == sizeof(g_blob);
    if (second) ok = p.putBytes("v2", g_blob2, sizeof(PersistBlob)) == sizeof(PersistBlob) && ok;
    else if (g_blob2 && p.isKey("v2")) p.remove("v2");
    p.end();
  }
  const uint32_t dt = micros() - t0;
  counters().value_flash_writes.fetch_add(1, std::memory_order_relaxed);
  atomicMax(counters().value_flash_write_max_us, dt);
  Lock l;
  if (!ok) g_val_dirty = true;  // retry at the next interval
  g_last_persist_ms = now;
  g_persisted_once = true;
  return ok;
}

MeterResult metersAdd(const char* id_in, const char* manufacturer, const char* name) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  char man[4] = {0};
  if (name && !utf8Valid(name)) return MeterResult::Invalid;
  if (manufacturer && *manufacturer) {
    if (wmbus::encodeManufacturer(manufacturer) == 0) return MeterResult::Invalid;
    for (int i = 0; i < 3; ++i) man[i] = static_cast<char>(toupper(manufacturer[i]));
  }
  const auto refused = [&id] {
    if (findAnyLocked(id) >= 0) return MeterResult::Exists;  // also the key of another point (D67)
    return g_count >= g_cap ? MeterResult::Full : MeterResult::Ok;
  };
  {
    Lock l;
    if (const MeterResult r = refused(); r != MeterResult::Ok) return r;
  }
  core::idStoreMakeRoom();  // not under the lock: the receive path needs it
  Lock l;
  if (const MeterResult r = refused(); r != MeterResult::Ok) return r;
  g_extras[g_count] = ExtrasSnapshot{};
  MeterEntry& e = g_meters[g_count];
  e = MeterEntry{};
  memcpy(e.cfg.id, id, 9);
  memcpy(e.cfg.manufacturer, man, 4);
  if (name) utf8Copy(e.cfg.name, name, sizeof(e.cfg.name));
  memcpy(e.point.id, id, 9);
  removePoint(id);  // a stale record of an earlier entry with this id
  g_count++;
  if (!save()) {
    g_count--;
    return MeterResult::StorageError;
  }
  g_gen++;
  return MeterResult::Ok;
}

MeterResult metersRemove(const char* id_in) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return MeterResult::NotFound;
  {  // a removed meter also loses its key and its measuring point record
    core::idStoreRemove(kKeyNs, id);
    removePoint(id);
  }
  for (size_t k = static_cast<size_t>(i); k + 1 < g_count; ++k) {
    g_meters[k] = g_meters[k + 1];
    g_extras[k] = g_extras[k + 1];
    memcpy(g_keys[k], g_keys[k + 1], 16);
  }
  wipe(g_keys[g_count - 1], 16);
  g_count--;
  g_val_dirty = true;  // drop its persisted reading at the next save
  g_gen++;
  return save() ? MeterResult::Ok : MeterResult::StorageError;
}

MeterResult metersRename(const char* id_in, const char* name) {
  char id[9];
  if (!normaliseMeterId(id_in, id) || name == nullptr || !utf8Valid(name)) return MeterResult::Invalid;
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return MeterResult::NotFound;
  utf8Copy(g_meters[i].cfg.name, name, sizeof(g_meters[i].cfg.name));
  g_gen++;
  return save() ? MeterResult::Ok : MeterResult::StorageError;
}

bool metersSeedFromDiscovery(const char* id_in) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return false;
  char man[4] = {0};
  {
    Lock l;
    const int i = findLocked(id);
    if (i < 0) return false;
    memcpy(man, g_meters[i].cfg.manufacturer, 4);
  }
  DeviceEntry d;
  if (!discoveryFind(id, man, d)) return false;  // outside the lock: discovery has its own
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return false;
  MeterStats& s = g_meters[i].stats;
  if (s.count > 0) return false;  // a real telegram arrived meanwhile
  wmbus::decodeManufacturer(d.m_field, s.last_manufacturer);
  s.last_version = d.version;
  s.last_type = d.device_type;
  s.ident_m = d.ident_m;
  s.ident_version = d.ident_version;
  s.ident_type = d.ident_type;
  s.ident_inner = d.ident_m != (d.m_field & 0x7FFF) || d.ident_version != d.version || d.ident_type != d.device_type;
  s.last_ci = d.ci;
  s.last_mode = d.mode;
  s.last_security_mode = d.security_mode;
  s.last_rssi_x2 = d.rssi_last_x2;
  s.first_ms = d.first_ms;
  s.last_ms = d.last_ms;
  if (d.value.has_value) {
    setValue(s, d.value, g_meters[i].point);
    s.value.restored = false;
    g_val_dirty = true;   // own meter now: keep its reading across restarts
    g_val_urgent = true;
  } else if (!s.value.has_value) {
    s.value = d.value;
  }
  s.seeded = true;
  s.updates++;
  g_gen++;  // consumers (MQTT) re-read the meter
  return true;
}

uint32_t metersGeneration() { return g_gen.load();
}

MeterResult metersSetKey(const char* id_in, const uint8_t key[16]) {
  char id[9];
  if (!normaliseMeterId(id_in, id) || key == nullptr) return MeterResult::Invalid;
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return MeterResult::NotFound;
  if (!core::idStorePut(kKeyNs, id, key, 16)) return MeterResult::StorageError;
  memcpy(g_keys[i], key, 16);
  g_meters[i].stats.key_set = true;
  g_meters[i].stats.updates++;
  g_gen++;
  return MeterResult::Ok;
}

MeterResult metersClearKey(const char* id_in) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return MeterResult::NotFound;
  core::idStoreRemove(kKeyNs, id);
  wipe(g_keys[i], 16);
  g_meters[i].stats.key_set = false;
  g_meters[i].stats.updates++;
  g_gen++;
  return MeterResult::Ok;
}

bool metersKeyByIndex(int idx, uint8_t out[16]) {
  Lock l;
  if (idx < 0 || static_cast<size_t>(idx) >= g_count || !g_meters[idx].stats.key_set) return false;
  memcpy(out, g_keys[idx], 16);
  return true;
}

bool metersKeyById(const char* id_in, uint8_t out[16]) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return false;
  Lock l;
  const int i = findLocked(id);
  if (i < 0 || !g_meters[i].stats.key_set) return false;
  memcpy(out, g_keys[i], 16);
  return true;
}

int metersMatch(const wmbus::Header& h) {
  if (!h.valid) return -1;
  Lock l;
  for (size_t i = 0; i < g_count; ++i) {
    const MeterConfig& c = g_meters[i].cfg;
    if (strcmp(c.id, h.id) != 0) continue;
    if (c.manufacturer[0] && strcmp(c.manufacturer, h.manufacturer) != 0) continue;
    return static_cast<int>(i);
  }
  return -1;
}

void metersRecord(int idx, const wmbus::Header& h, uint32_t now, int16_t rssi, uint8_t mode, bool crc_ok,
                  const ValueSnapshot* value, const wmbus::Extras* extras, uint8_t security, uint8_t driver) {
  Lock l;
  if (idx < 0 || static_cast<size_t>(idx) >= g_count) return;
  MeterStats& s = g_meters[idx].stats;
  s.updates++;
  if (!crc_ok) {
    s.crc_fail++;
    return;  // statistics only from fully valid frames
  }
  s.last_security = security;
  s.last_driver = driver;
  s.ident_m = h.ident_m;
  s.ident_version = h.ident_version;
  s.ident_type = h.ident_type;
  s.ident_inner = h.ident_inner;
  if (s.count == 0) {
    s.first_ms = now;
    s.last_version = h.version;
    s.last_type = h.device_type;
    memcpy(s.last_manufacturer, h.manufacturer, 4);
  } else {
    const uint32_t iv = now - s.last_ms;
    s.intervals_ms[s.i_head] = iv;
    s.i_head = static_cast<uint8_t>((s.i_head + 1) % kIntervalHistory);
    if (s.n_intervals < kIntervalHistory) s.n_intervals++;
    if (h.version != s.last_version || h.device_type != s.last_type || strcmp(h.manufacturer, s.last_manufacturer))
      s.address_changes++;
    s.last_version = h.version;
    s.last_type = h.device_type;
    memcpy(s.last_manufacturer, h.manufacturer, 4);
  }
  if (value) {
    if (value->has_value) {
      const bool changed = !s.value.has_value || s.dev_mantissa != value->mantissa ||
                           s.dev_exp10 != value->exp10 || strcmp(s.value.unit, value->unit) != 0;
      if (changed) {
        g_val_dirty = true;
        // First reading of this meter since boot: save promptly instead of
        // waiting for the 15 min window (bounded: once per meter and boot).
        if (!s.value.has_value || s.value.restored) g_val_urgent = true;
      }
      setValue(s, *value, g_meters[idx].point);
    } else if (!s.value.has_value) {
      s.value = *value;
    } else {
      s.value.status = value->status;
    }
  }
  if (extras) {
    ExtrasSnapshot& x = g_extras[idx];
    for (size_t k = 0; k < wmbus::kExtraCount; ++k) {
      const wmbus::ExtraValue& v = extras->v[k];
      if (!v.present) continue;  // keep what an earlier telegram type carried
      ExtraSnap& d = x.v[k];
      d.present = true;
      d.is_date = v.is_date;
      d.date_valid = v.date_valid;
      d.mantissa = v.mantissa;
      d.exp10 = v.exp10;
      d.unit = v.unit;
      d.year = v.year;
      d.month = v.month;
      d.day = v.day;
      d.storage = v.storage;
      d.at_ms = now;
    }
    if (extras->has_status) {
      x.has_status = true;
      x.status = extras->status;
      x.status_at_ms = now;
    }
    if (extras->has_flags) {
      x.has_flags = true;
      x.flags_rule = extras->flags_rule;
      x.flags = extras->flags;
      x.flags_at_ms = now;
    }
    if (extras->battery_known) {
      x.battery_known = true;
      x.battery_low = extras->battery_low;
    }
  }
  s.count++;
  s.last_ms = now;
  s.last_rssi_x2 = rssi;
  s.last_mode = mode;
  s.last_security_mode = static_cast<int8_t>(h.security_mode);
  s.last_ci = h.ci;
  s.rssi_hist_x2[s.r_head] = rssi;
  s.r_head = static_cast<uint8_t>((s.r_head + 1) % kRssiHistory);
  if (s.n_rssi < kRssiHistory) s.n_rssi++;
}

bool metersExtras(const char* id, ExtrasSnapshot& out) {
  Lock l;
  const int i = findLocked(id);
  if (i < 0) return false;
  out = g_extras[i];
  return true;
}

size_t metersSnapshot(MeterEntry* out, size_t cap) {
  Lock l;
  const size_t n = g_count < cap ? g_count : cap;
  for (size_t i = 0; i < n; ++i) out[i] = g_meters[i];
  return n;
}

bool metersPointOf(const char* meter_id, char point[9], int64_t& offset_u) {
  Lock l;
  for (size_t i = 0; i < g_count; ++i)
    if (!strcmp(g_meters[i].cfg.id, meter_id)) {
      memcpy(point, g_meters[i].point.id, 9);
      offset_u = g_meters[i].point.offset_u;
      return true;
    }
  for (size_t i = 0; i < g_count; ++i)
    if (g_meters[i].point.prev_id[0] && !strcmp(g_meters[i].point.prev_id, meter_id)) {
      memcpy(point, g_meters[i].point.id, 9);
      offset_u = g_meters[i].point.prev_offset_u;
      return true;
    }
  return false;
}

bool metersPointKey(const char* id_in, char point[9]) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return false;
  Lock l;
  const int i = findAnyLocked(id);
  if (i < 0) return false;
  memcpy(point, g_meters[i].point.id, 9);
  return true;
}

bool metersPointDetail(const char* id_in, PointDetail& out) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return false;
  Lock l;
  const int i = findAnyLocked(id);
  if (i < 0) return false;
  detailOf(static_cast<size_t>(i), out);
  return true;
}

MeterResult metersChange(const char* id_in, const char* new_in, const char* manufacturer, uint32_t date,
                         uint32_t applied, int64_t old_end_u, int64_t new_start_u, ChangeOut& out) {
  char id[9], nid[9], man[4] = {0};
  if (!normaliseMeterId(id_in, id) || !normaliseMeterId(new_in, nid) || !date) return MeterResult::Invalid;
  if (old_end_u < -kMaxMicro || old_end_u > kMaxMicro || new_start_u < -kMaxMicro || new_start_u > kMaxMicro)
    return MeterResult::Invalid;
  if (manufacturer && *manufacturer) {
    if (wmbus::encodeManufacturer(manufacturer) == 0) return MeterResult::Invalid;
    for (int k = 0; k < 3; ++k) man[k] = static_cast<char>(toupper(manufacturer[k]));
  }
  Lock l;
  const int ii = findAnyLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  const size_t i = static_cast<size_t>(ii);
  MeterEntry& e = g_meters[i];
  const bool same = !strcmp(e.cfg.id, nid);
  if (!same) {  // the new id must not be another entry's meter or point
    for (size_t k = 0; k < g_count; ++k)
      if (k != i && (!strcmp(g_meters[k].cfg.id, nid) || !strcmp(g_meters[k].point.id, nid))) return MeterResult::Exists;
  }
  PointDetail& d = g_pblob.d;  // shared work buffer, under g_mux
  detailOf(i, d);
  const int64_t off = d.ram.offset_u + old_end_u - new_start_u;
  if (off < -kMaxMicro || off > kMaxMicro) return MeterResult::Invalid;
  if (d.ram.n_changes == kMaxChanges) {  // keep the newest
    memmove(&d.changes[0], &d.changes[1], sizeof(MeterChange) * (kMaxChanges - 1));
    d.ram.n_changes--;
  }
  MeterChange& c = d.changes[d.ram.n_changes++];
  c = MeterChange{};
  c.date = date;
  c.applied = applied;
  memcpy(c.old_id, e.cfg.id, 9);
  memcpy(c.new_id, nid, 9);
  c.old_end_u = old_end_u;
  c.new_start_u = new_start_u;
  c.offset_before_u = d.ram.offset_u;
  if (!same) {
    memcpy(d.ram.prev_id, e.cfg.id, 9);
    d.ram.prev_offset_u = d.ram.offset_u;
  }
  d.ram.offset_u = off;
  if (!savePoint(nid, d)) return MeterResult::StorageError;
  if (!same) {
    const MeterConfig old = e.cfg;
    memcpy(e.cfg.id, nid, 9);
    memcpy(e.cfg.manufacturer, man, 4);
    if (!save()) {
      e.cfg = old;
      removePoint(nid);
      return MeterResult::StorageError;
    }
    removePoint(old.id);
    {  // the old meter's key goes with it (the new meter has its own)
      core::idStoreRemove(kKeyNs, old.id);
      wipe(g_keys[i], 16);
    }
    freshMeter(i);
  }
  e.point = d.ram;
  reapplyOffset(e);
  g_val_dirty = true;
  g_gen++;
  memcpy(out.point, e.point.id, 9);
  if (same) {  // values of this meter recorded since the reset day move with the offset
    out.delta_u = off - c.offset_before_u;
    out.from = date;
  }
  return MeterResult::Ok;
}

MeterResult metersChangeEdit(const char* id_in, uint32_t date, int64_t old_end_u, int64_t new_start_u,
                             ChangeOut& out) {
  char id[9];
  if (!normaliseMeterId(id_in, id) || !date) return MeterResult::Invalid;
  if (old_end_u < -kMaxMicro || old_end_u > kMaxMicro || new_start_u < -kMaxMicro || new_start_u > kMaxMicro)
    return MeterResult::Invalid;
  Lock l;
  const int ii = findAnyLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  MeterEntry& e = g_meters[ii];
  PointDetail& d = g_pblob.d;
  detailOf(static_cast<size_t>(ii), d);
  if (!d.ram.n_changes) return MeterResult::NotFound;
  MeterChange& c = d.changes[d.ram.n_changes - 1];
  const int64_t off = c.offset_before_u + old_end_u - new_start_u;
  if (off < -kMaxMicro || off > kMaxMicro) return MeterResult::Invalid;
  const MeterChange keep = c;
  c.date = date;
  c.old_end_u = old_end_u;
  c.new_start_u = new_start_u;
  out.delta_u = off - d.ram.offset_u;
  d.ram.offset_u = off;
  if (!savePoint(e.cfg.id, d)) {
    c = keep;
    return MeterResult::StorageError;
  }
  e.point = d.ram;
  reapplyOffset(e);
  g_val_dirty = true;
  g_gen++;
  memcpy(out.point, e.point.id, 9);
  if (!strcmp(c.old_id, c.new_id))  // correction: recorded from the (earlier) reset day on
    out.from = keep.date < c.date ? keep.date : c.date;
  else  // new meter: recorded since the change was entered
    out.from = c.applied ? c.applied : c.date;
  return MeterResult::Ok;
}

MeterResult metersChangeUndo(const char* id_in, ChangeOut& out) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  Lock l;
  const int ii = findAnyLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  const size_t i = static_cast<size_t>(ii);
  MeterEntry& e = g_meters[i];
  PointDetail& d = g_pblob.d;
  detailOf(i, d);
  if (!d.ram.n_changes) return MeterResult::NotFound;
  const MeterChange c = d.changes[d.ram.n_changes - 1];
  const bool same = !strcmp(c.old_id, c.new_id);
  if (!same)
    for (size_t k = 0; k < g_count; ++k)
      if (k != i && (!strcmp(g_meters[k].cfg.id, c.old_id) || !strcmp(g_meters[k].point.id, c.old_id)))
        return MeterResult::Exists;
  d.ram.n_changes--;
  out.delta_u = c.offset_before_u - d.ram.offset_u;
  out.from = same ? c.date : (c.applied ? c.applied : c.date);
  d.ram.offset_u = c.offset_before_u;
  // the meter before the remaining latest change (for late telegrams)
  d.ram.prev_id[0] = 0;
  d.ram.prev_offset_u = 0;
  for (int k = d.ram.n_changes - 1; k >= 0; --k)
    if (strcmp(d.changes[k].old_id, d.changes[k].new_id)) {
      memcpy(d.ram.prev_id, d.changes[k].old_id, 9);
      d.ram.prev_offset_u = d.changes[k].offset_before_u;
      break;
    }
  const char* target = same ? e.cfg.id : c.old_id;
  if (!savePoint(target, d)) return MeterResult::StorageError;
  if (!same) {
    const MeterConfig cur = e.cfg;
    memcpy(e.cfg.id, c.old_id, 9);
    e.cfg.manufacturer[0] = 0;
    if (!save()) {
      e.cfg = cur;
      removePoint(c.old_id);
      return MeterResult::StorageError;
    }
    removePoint(cur.id);
    {
      core::idStoreRemove(kKeyNs, cur.id);
      wipe(g_keys[i], 16);
    }
    freshMeter(i);
  }
  e.point = d.ram;
  reapplyOffset(e);
  g_val_dirty = true;
  g_gen++;
  memcpy(out.point, e.point.id, 9);
  return MeterResult::Ok;
}

MeterResult metersRefAdd(const char* id_in, uint32_t date, const char* meter_in, int64_t value_u) {
  char id[9];
  if (!normaliseMeterId(id_in, id) || !date || value_u < -kMaxMicro || value_u > kMaxMicro) return MeterResult::Invalid;
  Lock l;
  const int ii = findAnyLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  MeterEntry& e = g_meters[ii];
  char mid[9];
  if (meter_in && *meter_in) {
    if (!normaliseMeterId(meter_in, mid)) return MeterResult::Invalid;
  } else {
    memcpy(mid, e.cfg.id, 9);
  }
  PointDetail& d = g_pblob.d;
  detailOf(static_cast<size_t>(ii), d);
  bool known = !strcmp(mid, e.cfg.id);
  for (size_t k = 0; k < d.ram.n_changes && !known; ++k)
    known = !strcmp(d.changes[k].old_id, mid) || !strcmp(d.changes[k].new_id, mid);
  if (!known) return MeterResult::Invalid;  // a meter of this point only
  if (d.ram.n_refs == kMaxRefs) {  // drop the oldest
    memmove(&d.refs[0], &d.refs[1], sizeof(RefReading) * (kMaxRefs - 1));
    d.ram.n_refs--;
  }
  size_t at = d.ram.n_refs;  // sorted by date, a new one after equal dates
  while (at > 0 && d.refs[at - 1].date > date) --at;
  memmove(&d.refs[at + 1], &d.refs[at], sizeof(RefReading) * (d.ram.n_refs - at));
  d.refs[at] = RefReading{};
  d.refs[at].date = date;
  memcpy(d.refs[at].meter_id, mid, 9);
  d.refs[at].value_u = value_u;
  d.ram.n_refs++;
  if (!savePoint(e.cfg.id, d)) return MeterResult::StorageError;
  e.point = d.ram;
  e.stats.updates++;
  return MeterResult::Ok;
}

MeterResult metersRefRemove(const char* id_in, size_t index) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  Lock l;
  const int ii = findAnyLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  MeterEntry& e = g_meters[ii];
  PointDetail& d = g_pblob.d;
  detailOf(static_cast<size_t>(ii), d);
  if (index >= d.ram.n_refs) return MeterResult::NotFound;
  memmove(&d.refs[index], &d.refs[index + 1], sizeof(RefReading) * (d.ram.n_refs - index - 1));
  d.ram.n_refs--;
  if (!savePoint(e.cfg.id, d)) return MeterResult::StorageError;
  e.point = d.ram;
  e.stats.updates++;
  return MeterResult::Ok;
}

MeterResult metersPointRestore(const char* id_in, const PointDetail& in_) {
  char id[9];
  if (!normaliseMeterId(id_in, id)) return MeterResult::Invalid;
  PointDetail& d = g_pblob.d;
  Lock l;
  const int ii = findLocked(id);
  if (ii < 0) return MeterResult::NotFound;
  d = in_;
  sanitize(d);
  char t[9];
  if (!normaliseMeterId(d.ram.id, t)) return MeterResult::Invalid;
  for (size_t k = 0; k < g_count; ++k)
    if (static_cast<int>(k) != ii && (!strcmp(g_meters[k].cfg.id, t) || !strcmp(g_meters[k].point.id, t)))
      return MeterResult::Exists;
  for (size_t k = 0; k < d.ram.n_changes; ++k)
    if (!normaliseMeterId(d.changes[k].old_id, t) || !normaliseMeterId(d.changes[k].new_id, t) || !d.changes[k].date)
      return MeterResult::Invalid;
  for (size_t k = 0; k < d.ram.n_refs; ++k)
    if (!normaliseMeterId(d.refs[k].meter_id, t) || !d.refs[k].date) return MeterResult::Invalid;
  if (d.ram.offset_u < -kMaxMicro || d.ram.offset_u > kMaxMicro) return MeterResult::Invalid;
  if (d.ram.prev_id[0] && !normaliseMeterId(d.ram.prev_id, t)) d.ram.prev_id[0] = 0;
  if (!savePoint(id, d)) return MeterResult::StorageError;
  MeterEntry& e = g_meters[ii];
  e.point = d.ram;
  reapplyOffset(e);
  g_val_dirty = true;
  g_gen++;
  return MeterResult::Ok;
}

}  // namespace scanner
