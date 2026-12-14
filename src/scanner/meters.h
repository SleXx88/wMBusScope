#pragma once
// Whitelist of the user's own meters plus per-meter reception statistics.
// Only frames whose DLL address matches an entry are ever stored or shown.
// Configuration is persisted in NVS on explicit change only.

#include <stdint.h>

#include "meter_list.h"
#include "point_math.h"
#include "rx_types.h"
#include "wmbus_header.h"

namespace scanner {

// Upper bound. What a board really takes (8 without PSRAM, 16 with) comes from
// the memory plan: metersCapacity(). Buffers are sized by that, not by this.
constexpr size_t kMaxMeters = 16;
static_assert(kMaxMeters <= 2 * kMetersPerBlock, "two stored blocks");
constexpr size_t kIntervalHistory = 32;
constexpr size_t kRssiHistory = 32;

struct MeterStats {
  uint32_t count = 0;
  uint32_t crc_fail = 0;          // own address (block 1 ok) but later block bad
  uint32_t first_ms = 0;
  uint32_t last_ms = 0;
  int16_t last_rssi_x2 = 0;
  uint8_t last_mode = 0;          // RxMode
  int8_t last_security_mode = -1;
  uint8_t last_version = 0;
  uint8_t last_type = 0;
  uint8_t last_ci = 0;
  char last_manufacturer[4] = {0};
  // Identity triple (wmbus::Header::ident_*), for model and device class.
  uint16_t ident_m = 0;
  uint8_t ident_version = 0;
  uint8_t ident_type = 0;
  bool ident_inner = false;  // identity from the long TPL header
  uint32_t address_changes = 0;   // version/type/manufacturer differs from first frame
  uint32_t intervals_ms[kIntervalHistory] = {0};
  uint8_t n_intervals = 0, i_head = 0;
  int16_t rssi_hist_x2[kRssiHistory] = {0};
  uint8_t n_rssi = 0, r_head = 0;
  ValueSnapshot value;  // last decoded reading
  uint32_t updates = 0;  // incremented on every change (telegram, CRC error, seed)
  bool seeded = false;   // header/value taken over from the device list (count may be 0)
  bool key_set = false;  // an AES key is stored for this meter (the key itself never leaves meters.cpp)
  uint8_t last_security = 5;  // wmbus::Security of the last valid telegram (5 = Unknown)
  uint8_t last_driver = 0;    // wmbus::Driver used for it
  // Reading of the physical meter (value = this + offset of the point, D67).
  int64_t dev_mantissa = 0;
  int8_t dev_exp10 = 0;
};

// ---- measuring point (D67) ---------------------------------------------------
// A whitelist entry is a measuring point ("Messstelle", e.g. "Kaltwasser
// Wohnung"). When the physical meter is replaced, the entry takes the new
// meter id; daily history, tariff, MQTT entities and e-mail reports stay with
// the point. point.id is its stable key: the meter id the entry was created
// with (existing installations: point.id == meter id, nothing to migrate).
// Reading of the point = reading of the current meter + offset; every change
// adds (end reading of the old meter - start reading of the new one).
// Values of the point are int64 in micro units (1e-6 of the meter unit).
constexpr size_t kMaxChanges = 8;   // meter changes / corrections kept per point
constexpr size_t kMaxRefs = 8;      // manual reference readings per point

struct PointRam {  // part of every snapshot (MeterEntry)
  char id[9] = {0};        // stable key: daily file, tariff, MQTT topics
  char prev_id[9] = {0};   // meter before the last change ("" = none)
  int64_t offset_u = 0;    // added to the readings of the current meter
  int64_t prev_offset_u = 0;
  uint8_t n_changes = 0, n_refs = 0;
};
struct MeterChange {
  uint32_t date = 0;       // local YYYYMMDD of the change (as entered)
  uint32_t applied = 0;    // local YYYYMMDD when it was entered (0 = clock unknown)
  char old_id[9] = {0}, new_id[9] = {0};  // equal for a correction of the same meter
  int64_t old_end_u = 0, new_start_u = 0, offset_before_u = 0;
};
struct RefReading {        // reading taken from the meter's display by the user
  uint32_t date = 0;
  char meter_id[9] = {0};
  int64_t value_u = 0;     // device reading as read (not the point value)
};
struct PointDetail {
  PointRam ram;
  MeterChange changes[kMaxChanges];
  RefReading refs[kMaxRefs];
};


struct MeterEntry {
  MeterConfig cfg;
  MeterStats stats;
  PointRam point;  // measuring point (D67)
};

enum class MeterResult : uint8_t { Ok, Invalid, Exists, Full, NotFound, StorageError };
const char* toString(MeterResult r);

void metersBegin();  // load from NVS

// Normalises the id (upper case, must be exactly 8 hex digits).
bool normaliseMeterId(const char* in, char out[9]);

MeterResult metersAdd(const char* id, const char* manufacturer, const char* name);
MeterResult metersRemove(const char* id);
MeterResult metersRename(const char* id, const char* name);

// Take over what the device list already knows about a just-added meter
// (header data, RSSI, last seen, last reading), so it is complete at once
// instead of only after its next telegram. Returns true if data was found.
bool metersSeedFromDiscovery(const char* id);

// Returns index of the matching meter or -1. Used by the processor only.
int metersMatch(const wmbus::Header& h);
void metersRecord(int idx, const wmbus::Header& h, uint32_t uptime_ms, int16_t rssi_x2, uint8_t mode, bool crc_ok,
                  const ValueSnapshot* value, const wmbus::Extras* extras, uint8_t security = 0,
                  uint8_t driver = 0);

// AES-128 key of an own meter (OMS mode 5 / QUNDIS walk-by), provided by
// the user (CLAUDE.md §5: only legitimately provided, device specific keys).
// Stored in NVS "ms_keys" (not encrypted, see docs/dev/DECISIONS.md D22), held in
// RAM for the processor. Write-only towards the API: no function returns it
// except the copy-out for decryption, which the caller must wipe.
MeterResult metersSetKey(const char* id, const uint8_t key[16]);
MeterResult metersClearKey(const char* id);
bool metersKeyByIndex(int idx, uint8_t out[16]);    // processor
bool metersKeyById(const char* id, uint8_t out[16]);  // API (re-decoding stored telegrams)

// Additional values of one own meter (copy-out). Returns false if unknown id.
bool metersExtras(const char* id, ExtrasSnapshot& out);

// Persist the last readings of own meters (NVS "ms_mval"): only if changed,
// at most every kPersistIntervalMs (except the first reading of each meter
// after boot, which is saved promptly), all meters in one blob. force=true
// writes immediately (controlled restart). Returns true if written.
constexpr uint32_t kPersistIntervalMs = 15UL * 60UL * 1000UL;
bool metersPersistIfDue(bool force);

// Incremented on every whitelist change (add/remove/rename); lets consumers
// such as the MQTT publisher detect configuration changes cheaply.
uint32_t metersGeneration();

// Number of meters this board takes (after metersBegin()).
size_t metersCapacity();

// Copy-out snapshot for readers (API). Returns number of entries. `out` must
// hold metersCapacity() entries.
size_t metersSnapshot(MeterEntry* out, size_t cap);

// Permanent snapshot buffer of metersCapacity() entries from the memory plan
// (PSRAM when present). nullptr if there is no memory.
MeterEntry* metersSnapshotBuffer();

// Point of a meter id (current meter or the one before the last change) and
// the offset its readings get. False if the id belongs to no point.
bool metersPointOf(const char* meter_id, char point[9], int64_t& offset_u);
// Stable key for API paths: the current meter id or the point id -> point id.
bool metersPointKey(const char* id, char point[9]);
// Full record of a point (NVS), by current meter id or point id.
bool metersPointDetail(const char* id, PointDetail& out);

struct ChangeOut {           // what storage must shift after an edit/undo
  char point[9] = {0};
  uint32_t from = 0;         // first day to shift (local YYYYMMDD)
  int64_t delta_u = 0;
  const char* message = nullptr;
};
// Meter change (new_id != current) or correction of the same meter
// (new_id == current, e.g. after a reset). The old meter's key, extras and
// statistics are dropped; name, point id and its history stay.
// A correction reports in out the shift of the daily values recorded since
// its date; a change to a new meter shifts nothing (out.delta_u = 0).
MeterResult metersChange(const char* id, const char* new_id, const char* manufacturer, uint32_t date,
                         uint32_t applied, int64_t old_end_u, int64_t new_start_u, ChangeOut& out);
// Edit the readings/date of the latest change (typing error).
MeterResult metersChangeEdit(const char* id, uint32_t date, int64_t old_end_u, int64_t new_start_u,
                             ChangeOut& out);
// Undo the latest change (the entry gets the old meter id back).
MeterResult metersChangeUndo(const char* id, ChangeOut& out);
MeterResult metersRefAdd(const char* id, uint32_t date, const char* meter_id, int64_t value_u);
MeterResult metersRefRemove(const char* id, size_t index);
// Configuration backup (D65): restore the record of a point onto the entry
// with the given current meter id (validated; replaces what is there).
MeterResult metersPointRestore(const char* id, const PointDetail& in);

}  // namespace scanner
