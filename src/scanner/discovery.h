#pragma once
// Discovery table: every wM-Bus device received in range (own and foreign),
// keyed by its full link-layer address (manufacturer, ID, version, type).
//
// User decision 2026-12-01 (see docs/dev/DECISIONS.md D10): all devices in range
// are listed so that further own meters can be found and added. The table
// lives in RAM only (cleared at reboot), holds header metadata and reception
// statistics, no payload, and is never sent to MQTT or the serial log.
// Only frames whose first CRC block (containing the address) is valid count.
//
// D69 (2026-12-11): the table is only filled on request. Normal operation
// handles own meters only; foreign telegrams are counted, not decoded. A
// device search runs for a set time ("scan"), or permanently for experts
// ("continuous", persisted in NVS ms_disc/mode). The table is allocated when a
// search starts and freed when the list is cleared outside a search.

#include <stdint.h>

#include "rx_types.h"
#include "wmbus_header.h"

namespace scanner {

// 0.9.0: 160 (was 192, 112 B each on the heap) - least recently seen entries
// are evicted; see docs/dev/DECISIONS.md D23
// Capacity comes from the memory plan (core/resource_plan): 160 without PSRAM
// (~18 KB; 119 devices seen within 4 min at the reference site).
size_t discoveryCapacity();  // allocated entries, or the planned size while not allocated

enum class DiscoveryMode : uint8_t { Off = 0, Scan = 1, Continuous = 2 };
const char* toString(DiscoveryMode m);

struct DiscoveryStatus {
  DiscoveryMode mode = DiscoveryMode::Off;
  bool recording = false;        // telegrams of other devices are taken into the table now
  uint32_t scan_duration_s = 0;  // Scan: chosen duration
  uint32_t scan_remaining_s = 0; // Scan: 0 once finished
  uint32_t scan_age_s = 0;       // Scan: seconds since the start
  bool allocated = false;
};

struct DeviceEntry {
  uint16_t m_field;
  uint8_t id_bcd[4];
  uint8_t version;
  uint8_t device_type;
  uint8_t c_field;
  uint8_t ci;
  uint8_t tpl_ci;
  int8_t security_mode;     // -1 unknown
  int8_t encrypted_blocks;  // -1 unknown
  uint8_t mode;             // RxMode
  uint8_t format;           // wmbus::FrameFormat
  uint8_t l_field;
  bool ell;
  bool has_tpl_ci;
  // 0.9.0: placed here to use alignment padding (192 entries on the heap)
  uint8_t security;         // wmbus::Security of the last valid frame (never decrypted for foreign devices)
  uint8_t driver;           // wmbus::Driver selected for it
  uint8_t tpl_status;       // TPL status byte (if has_status)
  bool has_status;
  // Identity triple (wmbus::Header::ident_*): differs from the link layer
  // fields for meters behind a radio converter.
  uint16_t ident_m;
  uint8_t ident_version;
  uint8_t ident_type;
  uint32_t first_ms;
  uint32_t last_ms;
  uint32_t count;           // frames with valid address block
  uint32_t crc_fail;        // of those: later block invalid
  uint32_t iv_min_ms, iv_last_ms;
  int16_t rssi_last_x2, rssi_min_x2, rssi_max_x2;
  ValueSnapshot value;      // last decoded reading (unencrypted telegrams only)
};

void discoveryBegin();  // mode from NVS (default off)
// Off: stop recording, keep the list. Scan: empty list, record for scan_s
// seconds. Continuous: record until switched off. Persists Off/Continuous
// (a timed search ends at reboot). False if the table could not be allocated.
bool discoverySetMode(DiscoveryMode mode, uint32_t scan_s = 0, bool persist = true);
DiscoveryStatus discoveryStatus();
bool discoveryRecording();       // lock-free; the processor asks this for every foreign frame
bool discoveryContinuous();      // persisted setting (backup)
bool discoveryEnabled();         // = discoveryRecording() (older callers)
void discoveryRecord(const wmbus::Header& h, uint32_t uptime_ms, int16_t rssi_x2, uint8_t mode, uint8_t format,
                     bool crc_ok, const ValueSnapshot* value, uint8_t security = 0, uint8_t driver = 0);
// Copy out one page [offset, offset+cap). Returns entries copied; `total` =
// table size, `evicted` = entries dropped because the table was full.
size_t discoverySnapshot(DeviceEntry* out, size_t offset, size_t cap, size_t& total, uint32_t& evicted);
void discoveryClear();  // empties the list; frees its memory outside a search

// Most recently seen entry with this ID (8 digits) and, if given, this
// manufacturer code. Used when the user takes a device over as own meter.
bool discoveryFind(const char* id, const char* manufacturer, DeviceEntry& out);

}  // namespace scanner
