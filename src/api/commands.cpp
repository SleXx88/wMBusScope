#include "core/heap_watch.h"
#include "commands.h"

#include "capabilities.h"

#include <memory>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <math.h>
#include <time.h>

#include "app_context.h"
#include "board_profile.h"
#include "core/auth.h"
#include "core/flash_wear.h"
#include "core/log_ring.h"
#include "core/system_info.h"
#include "display/oled.h"
#include "board/custom_hw.h"
#include "api/web_assets.h"
#include "board/power.h"
#include "core/ota.h"
#include "core/ota_online.h"
#include "board/status_led.h"
#include "mail/mail_service.h"
#include "modbus/modbus_server.h"
#include "mqtt/mqtt_service.h"
#include "network/net_manager.h"
#include "scanner/discovery.h"
#include <Preferences.h>
#include "scanner/meters.h"
#include "scanner/processor.h"
#include "scanner/radio_settings.h"
#include "scanner/radio_task.h"
#if defined(MS_TEST_CC1101) && defined(MS_BOARD_CUSTOM)
#include "radio/cc1101.h"
#endif
#include "storage/sd_log.h"
#include "wmbus_catalog.h"
#include "wmbus_crypto.h"
#include "wmbus_flags.h"
#include "wmbus_values.h"
#include "core/resource_plan.h"
#include "costs/costs.h"
#include "core/backup.h"

namespace api {

namespace {

bool g_stream = false;
SemaphoreHandle_t g_guard = nullptr;
ApiCounters g_api_counters{};
esp_timer_handle_t g_restart_timer = nullptr;
core::LogEntry g_log_snap[24];
// Page buffers, sized by the memory plan and allocated once in commandsBegin().
scanner::DeviceEntry* g_dev_snap = nullptr;
size_t g_dev_snap_cap = 0;

// Static buffers for snapshot copies (serial task only; the API is served by
// one task at a time).
scanner::MeterEntry* g_meter_snap = nullptr;  // metersCapacity() entries, see commandsBegin()
scanner::TelegramRecord* g_tel_snap = nullptr;
size_t g_tel_snap_cap = 0;

CmdError err(const char* code, const char* msg) { return CmdError{code, msg}; }

void hexString(const uint8_t* b, size_t n, char* out, size_t cap) {
  static const char hx[] = "0123456789ABCDEF";
  size_t o = 0;
  for (size_t i = 0; i < n && o + 2 < cap; ++i) {
    out[o++] = hx[b[i] >> 4];
    out[o++] = hx[b[i] & 0x0F];
  }
  out[o] = 0;
}

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// Built into this firmware and receivable by the board's transceiver.
bool profileSupported(const radio::ProfileParams& p) { return p.implemented && radio::boardDriver().supports(p); }

void fillProfile(JsonObject o, const radio::ProfileParams& p) {
  o["id"] = static_cast<const char*>(p.id);
  o["description"] = p.description;
  o["modes"] = p.modes;
  o["frequency_hz"] = p.frequency_hz;
  o["chip_rate_cps"] = p.bitrate_bps;
  o["fdev_hz"] = p.fdev_hz;
  uint32_t rx_bw = 0, afc_bw = 0;
  radio::boardDriver().bandwidths(p, rx_bw, afc_bw);
  o["rx_bw_hz"] = rx_bw;  // single sideband, as used by this board's chip
  if (afc_bw) o["afc_bw_hz"] = afc_bw; else o["afc_bw_hz"] = nullptr;
  char sync[8];
  hexString(p.sync, p.sync_len, sync, sizeof(sync));
  o["sync_word"] = sync;
  o["supported"] = profileSupported(p);
  o["source"] = p.source;
}

void fillScanStatus(JsonObject o) {
  const scanner::RadioStatus s = scanner::radioStatus();
  o["state"] = scanner::toString(s.state);
  o["profile"] = s.profile ? s.profile->id : nullptr;
  if (s.profile) {
    o["frequency_hz"] = s.profile->frequency_hz;
    o["modes"] = s.profile->modes;
  }
  const uint32_t now = nowMs();
  o["scan_running_ms"] = s.scan_started_ms ? now - s.scan_started_ms : 0;
  o["scan_total_ms"] = s.scan_total_ms + (s.scan_started_ms ? now - s.scan_started_ms : 0);
  o["gaps"] = s.gaps;
  o["gap_total_ms"] = s.gap_total_ms;
  o["last_gap_reason"] = s.last_gap_reason;
  o["last_error"] = s.last_error;
  const auto& c = scanner::counters();
  o["frames_complete"] = c.frames_complete.load();
  o["own_frames"] = c.own_frames.load();
  o["crc_ok"] = c.crc_ok.load();
  o["crc_fail"] = c.crc_fail.load();
}

// Milliseconds since the last FIFO overrun, -1 if there was none since boot.
int64_t fifoOverrunAgoMs() {
  const uint32_t last = scanner::counters().fifo_overrun_last_ms.load(std::memory_order_relaxed);
  if (!last) return -1;
  return static_cast<uint32_t>(nowMs() - (last - 1));
}

void fillCounters(JsonObject o) {
  const auto& c = scanner::counters();
#define C(name) o[#name] = c.name.load(std::memory_order_relaxed)
  C(irq); C(rx_attempts); C(frames_complete); C(header_invalid); C(fifo_overruns); C(rx_timeouts);
  C(queue_drops); C(queue_max_depth); C(preamble_restarts); C(reinits); C(radio_errors); C(arm_retries);
  C(latency_max_us); C(frame_read_max_us); C(rx_gap_max_us); C(arm_fsrx_max_us);
  C(crc_ok); C(crc_fail); C(decode_errors); C(mode_c1); C(mode_t1); C(frame_a); C(frame_b);
  C(foreign_frames); C(foreign_qds); C(own_frames); C(own_crc_fail); C(ring_overwrites); C(values_decoded); C(value_flash_writes);
  C(value_flash_write_max_us);
  C(hi_c_prefix_near); C(hi_c_prefix_far); C(hi_c_length); C(hi_t_sym1); C(hi_t_sym2plus); C(hi_t_length);
  C(c_prefix_fixed); C(c_prefix_fixed_crc_ok);
#undef C
  if (const int64_t ago = fifoOverrunAgoMs(); ago >= 0) o["fifo_overrun_ago_ms"] = ago;
  else o["fifo_overrun_ago_ms"] = nullptr;
}

// RSSI at sync of rejected starts vs. complete frames, 10 dB bins (see rx_types.h).
void fillRssiHistograms(JsonObject o) {
  const auto& c = scanner::counters();
  o["bin_low_dbm"] = -120;
  o["bin_width_db"] = 10;
  JsonArray hi = o["header_invalid"].to<JsonArray>();
  JsonArray co = o["complete"].to<JsonArray>();
  for (size_t i = 0; i < scanner::Counters::kRssiBins; ++i) {
    hi.add(c.rssi_header_invalid[i].load(std::memory_order_relaxed));
    co.add(c.rssi_complete[i].load(std::memory_order_relaxed));
  }
}

// Carrier offset applied by the AFC, 10 kHz bins (see rx_types.h). SX1276 only.
void fillFreqOffsets(JsonObject o) {
  const auto& c = scanner::counters();
  o["bin_low_hz"] = -70000;
  o["bin_width_hz"] = 10000;
  JsonArray ok = o["crc_ok"].to<JsonArray>();
  JsonArray fail = o["crc_fail"].to<JsonArray>();
  JsonArray own = o["own"].to<JsonArray>();
  JsonArray ns = o["no_sync"].to<JsonArray>();
  for (size_t i = 0; i < scanner::Counters::kOffsetBins; ++i) {
    ok.add(c.offset_crc_ok[i].load(std::memory_order_relaxed));
    fail.add(c.offset_crc_fail[i].load(std::memory_order_relaxed));
    own.add(c.offset_own[i].load(std::memory_order_relaxed));
    ns.add(c.offset_no_sync[i].load(std::memory_order_relaxed));
  }
}

void fillValue(JsonObject o, const scanner::ValueSnapshot& v, uint32_t now) {
  o["value_status"] = scanner::valueStatusString(v);
  if (v.has_value) {
    char b[32];
    wmbus::formatDecimal(v.mantissa, v.exp10, b, sizeof(b));
    o["value"] = b;  // exact decimal text
    o["unit"] = static_cast<const char*>(v.unit);
    o["quantity"] = wmbus::toString(static_cast<wmbus::Quantity>(v.quantity));
    o["value_restored"] = v.restored;  // true: last reading from before the restart
    if (!v.restored) {
      o["value_age_ms"] = now - v.at_ms;
    } else if (v.utc_ms > 0 && net::timeSynced()) {
      struct timeval tv;
      gettimeofday(&tv, nullptr);
      const int64_t now_utc = static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
      o["value_age_ms"] = now_utc > v.utc_ms ? now_utc - v.utc_ms : 0;
    } else {
      o["value_age_ms"] = nullptr;
    }
    if (v.utc_ms > 0) {
      char ts[32];
      const time_t sec = static_cast<time_t>(v.utc_ms / 1000);
      struct tm tmv;
      gmtime_r(&sec, &tmv);
      strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &tmv);
      o["value_received_at_utc"] = ts;
    }
  } else {
    o["value"] = nullptr;
  }
  if (v.has_dt) {
    char b[24];
    if (v.dt_has_time)
      snprintf(b, sizeof(b), "%04u-%02u-%02uT%02u:%02u", v.dt_year, v.dt_month, v.dt_day, v.dt_hour, v.dt_min);
    else
      snprintf(b, sizeof(b), "%04u-%02u-%02u", v.dt_year, v.dt_month, v.dt_day);
    o["meter_time"] = b;  // meter's own clock, local time of the meter
  }
}

// TPL status byte (EN 13757-7): bits 0-1 application status, bit 2 power
// low, bit 3 permanent error, bit 4 temporary error, bits 5-7 manufacturer.
void fillMeterStatus(JsonObject o, uint8_t st) {
  char b[6];
  snprintf(b, sizeof(b), "0x%02X", st);
  o["byte"] = b;
  static const char* const app[] = {"ok", "busy", "error", "abnormal"};
  o["application"] = app[st & 0x03];
  o["power_low"] = (st & 0x04) != 0;
  o["permanent_error"] = (st & 0x08) != 0;
  o["temporary_error"] = (st & 0x10) != 0;
  o["manufacturer_bits"] = (st >> 5) & 0x07;
}

void toExtrasSnapshot(const wmbus::Extras& in, uint32_t at_ms, scanner::ExtrasSnapshot& out) {
  out = scanner::ExtrasSnapshot{};
  for (size_t k = 0; k < wmbus::kExtraCount; ++k) {
    const wmbus::ExtraValue& v = in.v[k];
    if (!v.present) continue;
    scanner::ExtraSnap& d = out.v[k];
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
    d.at_ms = at_ms;
  }
  out.has_status = in.has_status;
  out.status = in.status;
  out.status_at_ms = at_ms;
  out.has_flags = in.has_flags;
  out.flags_rule = in.flags_rule;
  out.flags = in.flags;
  out.flags_at_ms = at_ms;
  out.battery_known = in.battery_known;
  out.battery_low = in.battery_low;
}

// Battery summary: only what the device sends (D43). Omitted if nothing.
void fillBattery(JsonObject o, const scanner::ExtrasSnapshot& x) {
  const scanner::ExtraSnap& d = x.v[static_cast<size_t>(wmbus::Extra::BatteryDays)];
  const scanner::ExtraSnap& p = x.v[static_cast<size_t>(wmbus::Extra::BatteryPercent)];
  const scanner::ExtraSnap& v = x.v[static_cast<size_t>(wmbus::Extra::BatteryVoltage)];
  if (!x.has_status && !x.battery_known && !d.present && !p.present && !v.present) return;
  JsonObject b = o["battery"].to<JsonObject>();
  b["warning"] = scanner::batteryWarning(x);
  JsonArray src = b["sources"].to<JsonArray>();
  if (x.has_status) src.add("status_byte");
  if (x.battery_known) src.add("manufacturer_flags");
  if (d.present) b["days"] = d.mantissa;
  if (p.present) b["percent"] = p.mantissa;
  if (v.present) {
    char t[16];
    wmbus::formatDecimal(v.mantissa, v.exp10, t, sizeof(t));
    b["voltage"] = t;
  }
}

// Additional values (see wmbus::Extra). with_age: per-value age (meter view).
void fillExtras(JsonObject o, const scanner::ExtrasSnapshot& x, uint32_t now, bool with_age) {
  JsonObject e = o["extras"].to<JsonObject>();
  for (size_t k = 0; k < wmbus::kExtraCount; ++k) {
    const scanner::ExtraSnap& v = x.v[k];
    if (!v.present) continue;
    JsonObject j = e[wmbus::key(static_cast<wmbus::Extra>(k))].to<JsonObject>();
    char b[24];
    if (v.is_date) {
      if (v.date_valid) {
        snprintf(b, sizeof(b), "%04u-%02u-%02u", v.year, v.month, v.day);
        j["date"] = b;
      } else {
        j["date"] = nullptr;  // record present, date not set in the meter
      }
    } else {
      wmbus::formatDecimal(v.mantissa, v.exp10, b, sizeof(b));
      j["value"] = b;
      j["unit"] = static_cast<const char*>(v.unit);
    }
    if (v.storage) j["storage"] = v.storage;
    if (with_age) j["age_ms"] = now - v.at_ms;
  }
  if (x.has_status) {
    JsonObject s = o["meter_status"].to<JsonObject>();
    fillMeterStatus(s, x.status);
    if (with_age) s["age_ms"] = now - x.status_at_ms;
  }
  char ft[96] = "";
  if (x.has_flags) {
    JsonObject f = o["meter_flags"].to<JsonObject>();
    const wmbus::FlagRule* r = wmbus::flagRule(x.flags_rule);
    f["field"] = r ? r->field : "";
    char b[12];
    snprintf(b, sizeof(b), "0x%08lX", static_cast<unsigned long>(x.flags));
    f["value"] = b;
    wmbus::flagText(x.flags_rule, x.flags, ft, sizeof(ft));
    f["text"] = ft;
    if (with_age) f["age_ms"] = now - x.flags_at_ms;
  }
  fillBattery(o, x);
}

uint32_t median(uint32_t* v, size_t n) {
  // small n (<= 32): insertion sort on a copy
  for (size_t i = 1; i < n; ++i) {
    uint32_t x = v[i];
    size_t j = i;
    while (j > 0 && v[j - 1] > x) { v[j] = v[j - 1]; --j; }
    v[j] = x;
  }
  return n ? (n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2) : 0;
}

// Identification from the header triple (flash catalog, see wmbus_catalog.h).
// compact: device list pages (heap) - no family id, certainty only with a model.
// inner: the triple comes from the long TPL header (meter behind a radio
// converter, wmbus::Header::ident_inner).
void fillIdentity(JsonObject o, uint16_t m, uint8_t version, uint8_t type, uint8_t driver_hint, bool compact = false,
                  bool inner = false) {
  const wmbus::Identification id = wmbus::identify(m, version, type, static_cast<wmbus::Driver>(driver_hint));
  if (inner) o["identity_from_tpl"] = true;
  if (id.manufacturer_name) o["manufacturer_name"] = id.manufacturer_name;
  else o["manufacturer_name"] = nullptr;
  o["device_class"] = wmbus::toString(id.cls);
  if (id.family >= 0) {
    const wmbus::FamilyRow& f = wmbus::familyAt(static_cast<size_t>(id.family));
    o["model"] = f.model;
    if (!compact) o["family"] = static_cast<const char*>(f.id);
    // compact: "identified" is the default and omitted
    if (!compact || id.certainty != wmbus::Certainty::Identified) o["model_certainty"] = wmbus::toString(id.certainty);
  } else if (!compact) {
    o["model"] = nullptr;
    o["family"] = nullptr;
    o["model_certainty"] = wmbus::toString(id.certainty);
  }
  o["driver"] = wmbus::toString(id.driver);
  o["support_level"] = id.level;
}

// Encryption state (wmbus::Security): none | key_missing | decrypted |
// decryption_failed | method_not_supported | unknown | scrambled | descrambled.
// Device search state (D69), in GET /devices and PUT /discovery.
void fillDiscovery(JsonObject o) {
  const scanner::DiscoveryStatus st = scanner::discoveryStatus();
  o["mode"] = scanner::toString(st.mode);
  o["recording"] = st.recording;
  o["enabled"] = st.recording;  // before D69
  o["persistent"] = st.mode == scanner::DiscoveryMode::Continuous;
  if (st.mode == scanner::DiscoveryMode::Scan) {
    o["scan_duration_s"] = st.scan_duration_s;
    o["scan_remaining_s"] = st.scan_remaining_s;
    o["scan_age_s"] = st.scan_age_s;
  }
  o["capacity"] = scanner::discoveryCapacity();
  o["allocated"] = st.allocated;
}

void fillSecurity(JsonObject o, uint8_t sec) {
  o["encryption"] = wmbus::toString(static_cast<wmbus::Security>(sec));
}

void fillPointBrief(JsonObject o, const scanner::MeterEntry& e);

void fillMeter(JsonObject o, const scanner::MeterEntry& e) {
  const scanner::MeterStats& s = e.stats;
  o["id"] = static_cast<const char*>(e.cfg.id);
  fillPointBrief(o, e);
  o["manufacturer_filter"] = e.cfg.manufacturer[0] ? e.cfg.manufacturer : nullptr;
  o["name"] = static_cast<const char*>(e.cfg.name);
  o["count"] = s.count;
  o["crc_fail"] = s.crc_fail;
  const uint32_t now = nowMs();
  o["seeded_from_device_list"] = s.seeded && s.count == 0;
  o["key_set"] = s.key_set;
  if (s.count == 0 && !s.seeded) {
    // Nothing received since this boot; a reading restored from flash is
    // still reported (value_restored = true).
    o["last_seen_ms_ago"] = nullptr;
    if (s.value.has_value) fillValue(o, s.value, now);
    return;
  }
  o["first_seen_uptime_ms"] = s.first_ms;
  o["last_seen_uptime_ms"] = s.last_ms;
  o["last_seen_ms_ago"] = now - s.last_ms;
  o["last_rssi_dbm"] = s.last_rssi_x2 / 2.0;
  o["last_mode"] = scanner::toString(static_cast<scanner::RxMode>(s.last_mode));
  o["manufacturer"] = static_cast<const char*>(s.last_manufacturer);
  o["version"] = s.last_version;
  char t[5];
  snprintf(t, sizeof(t), "0x%02X", s.last_type);
  o["device_type"] = t;
  o["device_type_name"] = wmbus::mediumName(wmbus::encodeManufacturer(s.last_manufacturer), s.last_type);
  snprintf(t, sizeof(t), "0x%02X", s.last_ci);
  o["ci"] = t;
  if (s.last_security_mode >= 0) o["security_mode"] = s.last_security_mode;
  else o["security_mode"] = nullptr;
  o["address_changes"] = s.address_changes;
  fillSecurity(o, s.last_security);
  fillIdentity(o, s.ident_m, s.ident_version, s.ident_type, s.last_driver, false, s.ident_inner);
  fillValue(o, s.value, now);
  if (s.value.has_value && !s.value.restored)
    o["value_source"] = s.value.from_walk_by ? "qds_walk_by" : "data_record";
  {
    static scanner::ExtrasSnapshot xs;  // dispatch is serialised
    if (scanner::metersExtras(e.cfg.id, xs)) fillExtras(o, xs, now, true);
  }
  if (s.n_intervals) {
    uint32_t tmp[scanner::kIntervalHistory];
    uint32_t mn = UINT32_MAX, mx = 0;
    for (size_t i = 0; i < s.n_intervals; ++i) {
      tmp[i] = s.intervals_ms[i];
      mn = tmp[i] < mn ? tmp[i] : mn;
      mx = tmp[i] > mx ? tmp[i] : mx;
    }
    JsonObject iv = o["interval_ms"].to<JsonObject>();
    iv["min"] = mn;
    iv["max"] = mx;
    iv["median"] = median(tmp, s.n_intervals);
    iv["samples"] = s.n_intervals;
  }
  JsonArray rh = o["rssi_history_dbm"].to<JsonArray>();
  for (size_t i = 0; i < s.n_rssi; ++i) {  // oldest first
    const size_t k = (s.r_head + scanner::kRssiHistory - s.n_rssi + i) % scanner::kRssiHistory;
    rh.add(s.rssi_hist_x2[k] / 2.0);
  }
}

const char* argStr(JsonObjectConst a, const char* k) { return a[k].is<const char*>() ? a[k].as<const char*>() : nullptr; }

CmdError meterResult(scanner::MeterResult r) {
  switch (r) {
    case scanner::MeterResult::Ok: return {};
    case scanner::MeterResult::Invalid: return err("invalid_argument", "meter id must be 8 hex/BCD digits; manufacturer 3 letters");
    case scanner::MeterResult::Exists: return err("conflict", "meter already on whitelist");
    case scanner::MeterResult::Full: return err("limit", scanner::metersCapacity() > scanner::kMetersPerBlock
                              ? "whitelist full (16 meters)"
                              : "whitelist full (8 meters on this board)");
    case scanner::MeterResult::NotFound: return err("not_found", "meter not on whitelist");
    default: return err("storage_error", "NVS write failed");
  }
}

// ---- measuring point (D67) ----------------------------------------------------
// Readings as text ("128,450") or JSON number -> micro units.
bool argMicro(JsonVariantConst v, int64_t& out) {
  if (v.is<const char*>()) return scanner::parseMicro(v.as<const char*>(), out);
  if (v.is<double>() || v.is<long>()) {
    char b[40];
    snprintf(b, sizeof(b), "%.6f", v.as<double>());
    return scanner::parseMicro(b, out);
  }
  return false;
}

// "YYYY-MM-DD" -> YYYYMMDD (2000..2099, a real calendar day).
bool argDate(JsonVariantConst v, uint32_t& out) {
  const char* s = v.is<const char*>() ? v.as<const char*>() : "";
  int y, m, d;
  if (strlen(s) != 10 || s[4] != '-' || s[7] != '-' || sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3) return false;
  if (y < 2000 || y > 2099 || m < 1 || m > 12 || d < 1 || d > costs::daysIn(y, m)) return false;
  out = static_cast<uint32_t>(y * 10000 + m * 100 + d);
  return true;
}

uint32_t localToday() {
  struct tm lt;
  if (!net::localTime(lt)) return 0;
  return static_cast<uint32_t>((lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday);
}

void putDate(JsonObject o, const char* k, uint32_t d) {
  if (!d) {
    o[k] = nullptr;
    return;
  }
  char b[12];
  snprintf(b, sizeof(b), "%04lu-%02lu-%02lu", static_cast<unsigned long>(d / 10000),
           static_cast<unsigned long>(d / 100 % 100), static_cast<unsigned long>(d % 100));
  o[k] = b;
}

void putMicro(JsonObject o, const char* k, int64_t u, int min_dec = 0) {
  char b[32];
  scanner::formatMicro(u, b, sizeof(b), min_dec);
  o[k] = b;
}

// Short form in every meter of GET /meters.
void fillPointBrief(JsonObject o, const scanner::MeterEntry& e) {
  JsonObject p = o["point"].to<JsonObject>();
  p["id"] = static_cast<const char*>(e.point.id);
  putMicro(p, "offset", e.point.offset_u);
  p["changes"] = e.point.n_changes;
  p["references"] = e.point.n_refs;
  if (e.point.offset_u && e.stats.value.has_value) {
    char b[32];
    wmbus::formatDecimal(e.stats.dev_mantissa, e.stats.dev_exp10, b, sizeof(b));
    o["device_value"] = b;  // reading on the meter's own display
  }
}

// Offset that readings of meter `id` had on day `date` (walk of the changes).
bool offsetAt(const scanner::PointDetail& d, const char* cur_id, const char* id, uint32_t date, int64_t& off) {
  const char* meter = d.ram.n_changes ? d.changes[0].old_id : cur_id;
  int64_t o = d.ram.n_changes ? d.changes[0].offset_before_u : d.ram.offset_u;
  for (size_t k = 0; k < d.ram.n_changes; ++k) {
    const scanner::MeterChange& c = d.changes[k];
    if (c.date > date) break;
    meter = c.new_id;
    o = k + 1 < d.ram.n_changes ? d.changes[k + 1].offset_before_u : d.ram.offset_u;
  }
  if (!strcmp(meter, id)) {
    off = o;
    return true;
  }
  for (int k = static_cast<int>(d.ram.n_changes) - 1; k >= 0; --k) {  // newest use of that meter
    const scanner::MeterChange& c = d.changes[k];
    if (!strcmp(c.new_id, id)) {
      off = static_cast<size_t>(k) + 1 < d.ram.n_changes ? d.changes[k + 1].offset_before_u : d.ram.offset_u;
      return true;
    }
    if (!strcmp(c.old_id, id)) {
      off = c.offset_before_u;
      return true;
    }
  }
  return false;
}

struct RefLookup {
  uint32_t dates[scanner::kMaxRefs];
  double last[scanner::kMaxRefs];
  uint8_t dec[scanner::kMaxRefs];
  bool found[scanner::kMaxRefs];
  size_t n;
};

// GET /meters/{id}/point: changes, reference readings with the recorded value
// of that day for comparison.
void fillPoint(JsonObject o, const scanner::MeterEntry& e, const scanner::PointDetail& d) {
  o["meter_id"] = static_cast<const char*>(e.cfg.id);
  o["name"] = static_cast<const char*>(e.cfg.name);
  o["point_id"] = static_cast<const char*>(e.point.id);
  putMicro(o, "offset", e.point.offset_u);
  o["max_changes"] = scanner::kMaxChanges;
  o["max_references"] = scanner::kMaxRefs;
  const scanner::ValueSnapshot& v = e.stats.value;
  if (v.has_value) {
    char b[32];
    wmbus::formatDecimal(v.mantissa, v.exp10, b, sizeof(b));
    o["value"] = b;
    wmbus::formatDecimal(e.stats.dev_mantissa, e.stats.dev_exp10, b, sizeof(b));
    o["device_value"] = b;
    o["unit"] = static_cast<const char*>(v.unit);
    o["value_restored"] = v.restored;
  } else {
    o["value"] = nullptr;
    o["device_value"] = nullptr;
  }
  const int mind = v.has_value && v.exp10 < 0 ? -v.exp10 : 0;
  JsonArray ch = o["changes"].to<JsonArray>();
  for (size_t k = 0; k < d.ram.n_changes; ++k) {
    const scanner::MeterChange& c = d.changes[k];
    JsonObject j = ch.add<JsonObject>();
    putDate(j, "date", c.date);
    putDate(j, "applied", c.applied);
    j["kind"] = strcmp(c.old_id, c.new_id) ? "change" : "correction";
    j["old_id"] = static_cast<const char*>(c.old_id);
    j["new_id"] = static_cast<const char*>(c.new_id);
    putMicro(j, "old_end", c.old_end_u, mind);
    putMicro(j, "new_start", c.new_start_u, mind);
    putMicro(j, "offset_before", c.offset_before_u);
    putMicro(j, "offset_after", k + 1 < d.ram.n_changes ? d.changes[k + 1].offset_before_u : d.ram.offset_u);
  }
  // recorded value (last of the day) on the days of the reference readings
  static RefLookup lk;  // dispatch is serialised
  lk.n = d.ram.n_refs;
  for (size_t k = 0; k < lk.n; ++k) {
    lk.dates[k] = d.refs[k].date;
    lk.found[k] = false;
  }
  if (lk.n)
    storage::forEachDay(
        e.point.id,
        [](const storage::DayRow& r, void* ctx) {
          RefLookup& l = *static_cast<RefLookup*>(ctx);
          if (!r.has_value) return;
          for (size_t k = 0; k < l.n; ++k)
            if (l.dates[k] == r.date) {
              l.found[k] = true;
              l.last[k] = r.last;
              l.dec[k] = r.decimals;
            }
        },
        &lk);
  JsonArray rf = o["references"].to<JsonArray>();
  for (size_t k = 0; k < d.ram.n_refs; ++k) {
    const scanner::RefReading& r = d.refs[k];
    JsonObject j = rf.add<JsonObject>();
    j["index"] = k;
    putDate(j, "date", r.date);
    j["meter_id"] = static_cast<const char*>(r.meter_id);
    putMicro(j, "value", r.value_u, mind);
    int64_t off = 0;
    const bool known = offsetAt(d, e.cfg.id, r.meter_id, r.date, off);
    if (known) putMicro(j, "point_value", r.value_u + off, mind);
    else j["point_value"] = nullptr;
    if (lk.found[k]) {
      char b[32];
      snprintf(b, sizeof(b), "%.*f", lk.dec[k], lk.last[k]);
      j["recorded_day_last"] = b;  // last recorded point value of that day
      if (known) {
        const double diff = static_cast<double>(r.value_u + off) / scanner::kMicro - lk.last[k];
        int dec = lk.dec[k];
        if (scanner::microDecimals(r.value_u + off) > dec) dec = scanner::microDecimals(r.value_u + off);
        snprintf(b, sizeof(b), "%.*f", dec, fabs(diff) < 0.5e-6 ? 0.0 : diff);
        j["difference"] = b;
      }
    } else {
      j["recorded_day_last"] = nullptr;
    }
  }
}

// Entry by current meter id or point id -> snapshot copy. Index or -1.
int pointEntry(const char* id, scanner::MeterEntry* snap, size_t& n) {
  char key[9];
  if (!id || !scanner::metersPointKey(id, key)) return -1;
  n = scanner::metersSnapshot(snap, scanner::metersCapacity());
  for (size_t i = 0; i < n; ++i)
    if (!strcmp(snap[i].point.id, key)) return static_cast<int>(i);
  return -1;
}

}  // namespace

Guard::Guard() {
  // Created on first use from setup() before any other task uses the API.
  if (g_guard == nullptr) g_guard = xSemaphoreCreateRecursiveMutex();
  xSemaphoreTakeRecursive(g_guard, portMAX_DELAY);
}
Guard::~Guard() { xSemaphoreGiveRecursive(g_guard); }

ApiCounters& apiCounters() { return g_api_counters; }

bool streamEnabled() { return g_stream; }

void scheduleRestart(uint32_t delay_ms) {
  scanner::metersPersistIfDue(true);  // keep the latest own readings across the restart
  storage::requestFlush();            // flash log: write the waiting telegrams (loop task, within 1 s)
  if (g_restart_timer == nullptr) {
    esp_timer_create_args_t a = {};
    a.callback = [](void*) { ESP.restart(); };
    a.name = "restart";
    esp_timer_create(&a, &g_restart_timer);
  }
  esp_timer_start_once(g_restart_timer, static_cast<uint64_t>(delay_ms) * 1000ULL);
}

void fillTelegram(JsonObject o, const scanner::TelegramRecord& r, bool with_values, bool with_records,
                  bool with_decoded) {
  scanner::MeterEntry* me = nullptr;
  const size_t n = scanner::metersSnapshot(g_meter_snap, scanner::metersCapacity());
  if (r.meter_index < n) me = &g_meter_snap[r.meter_index];
  const radio::ProfileParams* prof = scanner::radioStatus().profile;
  const wmbus::Header& h = r.hdr;
  char t[8];
  o["schema_version"] = 1;
  o["boot_id"] = core::bootId();
  o["seq"] = r.seq;
  const int64_t utc = net::utcMsForUptime(r.uptime_ms);
  if (utc > 0) {
    char ts[40];
    const time_t sec = static_cast<time_t>(utc / 1000);
    struct tm tmv;
    gmtime_r(&sec, &tmv);
    const size_t k = strftime(ts, sizeof(ts) - 6, "%Y-%m-%dT%H:%M:%S", &tmv);
    snprintf(ts + k, sizeof(ts) - k, ".%03uZ", static_cast<unsigned>(utc % 1000));
    o["received_at_utc"] = ts;
    o["time_quality"] = "ntp";  // uptime mapped with the current NTP offset
  } else {
    o["received_at_utc"] = nullptr;
    o["time_quality"] = "unsynced";
  }
  o["uptime_ms"] = r.uptime_ms;
  o["meter_id"] = static_cast<const char*>(h.id);
  o["meter_name"] = me ? me->cfg.name : "";
  o["manufacturer"] = h.manufacturer[0] ? h.manufacturer : nullptr;
  snprintf(t, sizeof(t), "0x%04X", h.m_field);
  o["manufacturer_code"] = t;
  o["version"] = h.version;
  snprintf(t, sizeof(t), "0x%02X", h.device_type);
  o["device_type"] = t;
  o["device_type_name"] = wmbus::mediumName(h.m_field, h.device_type);
  o["mode"] = scanner::toString(r.mode);
  o["frequency_hz"] = prof ? prof->frequency_hz : 0;
  o["rssi_dbm"] = r.rssi_dbm_x2 / 2.0;
  o["length"] = r.raw_len;
  o["l_field"] = h.l_field;
  o["frame_format"] = wmbus::toString(r.format);
  o["raw_format"] = r.mode == scanner::RxMode::T1
                        ? "t1_3of6_decoded_link_layer_with_crc"
                        : (r.format == wmbus::FrameFormat::B ? "c1_frame_b_link_layer_with_crc"
                                                             : "c1_frame_a_link_layer_with_crc");
  o["crc_status"] = wmbus::toString(r.crc);
  snprintf(t, sizeof(t), "0x%02X", h.c_field);
  o["c_field"] = t;
  if (h.has_ci) { snprintf(t, sizeof(t), "0x%02X", h.ci); o["ci"] = t; } else o["ci"] = nullptr;
  if (h.has_tpl_ci) { snprintf(t, sizeof(t), "0x%02X", h.tpl_ci); o["tpl_ci"] = t; } else o["tpl_ci"] = nullptr;
  o["ell"] = h.has_ell;
  if (h.security_mode >= 0) o["security_mode"] = h.security_mode; else o["security_mode"] = nullptr;
  if (h.encrypted_blocks >= 0) o["encrypted_blocks"] = h.encrypted_blocks; else o["encrypted_blocks"] = nullptr;
  if (h.has_cfg) { snprintf(t, sizeof(t), "0x%04X", h.cfg); o["config_field"] = t; }
  o["access_no"] = h.access_no;
  o["decode_status"] = scanner::toString(r.decode);
  fillSecurity(o, r.security);
  fillIdentity(o, h.ident_m, h.ident_version, h.ident_type, r.driver, false, h.ident_inner);
  // Decoded data (own telegrams): re-strip the stored link layer and decrypt
  // it again with the stored key (RAM only, the key is never returned).
  if (!with_decoded) {
    o["records_status"] = "omitted";  // brief form: details via GET /telegrams/{seq}
  } else {
    static uint8_t data[wmbus::kMaxData];
    static wmbus::Header hd;
    size_t data_len = 0;
    wmbus::Security sec;
    const bool ok = scanner::restoreTelegram(r, data, sizeof(data), data_len, hd, sec);
    size_t apl = 0;
    wmbus::DecodeResult why = wmbus::DecodeResult::NoApplicationData;
    if (ok && with_values) {
      // Named values (generic EN 13757-3 + manufacturer specific decoders).
      JsonArray va = o["values"].to<JsonArray>();
      struct VCtx { JsonArray a; int n; };
      VCtx vc{va, 0};
      const wmbus::ValueResult vr = wmbus::forEachValue(
          data, data_len, hd,
          [](const wmbus::Value& v, void* cp) {
            VCtx& c = *static_cast<VCtx*>(cp);
            if (++c.n > 40) return false;
            JsonObject x = c.a.add<JsonObject>();
            x["key"] = static_cast<const char*>(v.key);
            x["quantity"] = wmbus::toString(v.quantity);
            x["kind"] = wmbus::toString(v.kind);
            char b[40];
            switch (v.kind) {
              case wmbus::ValueKind::Number:
                wmbus::formatDecimal(v.mantissa, v.exp10, b, sizeof(b));
                x["value"] = b;
                if (v.unit && v.unit[0]) x["unit"] = static_cast<const char*>(v.unit);
                break;
              case wmbus::ValueKind::Date:
              case wmbus::ValueKind::DateTime:
                if (!v.valid) {
                  x["value"] = nullptr;
                } else if (v.kind == wmbus::ValueKind::DateTime) {
                  snprintf(b, sizeof(b), "%04u-%02u-%02uT%02u:%02u", v.year, v.month, v.day, v.hour, v.minute);
                  x["value"] = b;
                } else {
                  snprintf(b, sizeof(b), "%04u-%02u-%02u", v.year, v.month, v.day);
                  x["value"] = b;
                }
                break;
              default:
                x["value"] = static_cast<const char*>(v.text);
                if (!v.valid) x["raw"] = true;
                break;
            }
            if (v.storage) x["storage"] = v.storage;
            if (v.tariff) x["tariff"] = v.tariff;
            if (v.subunit) x["subunit"] = v.subunit;
            if (v.function != wmbus::RecordFunction::Instantaneous) {
              static const char* const fn[] = {"instantaneous", "maximum", "minimum", "during_error"};
              x["function"] = fn[static_cast<int>(v.function) & 3];
            }
            if (v.synthetic) x["source"] = "driver";
            return true;
          },
          &vc);
      o["values_status"] = wmbus::toString(vr.result);
      o["values_driver"] = wmbus::toString(vr.driver);
    }
    if (!with_records) {
      // records omitted (event): see GET /telegrams/{seq}
    } else if (ok && hd.tpl != wmbus::TplType::Mfct && wmbus::locateApl(data, data_len, hd, apl, why)) {
      JsonArray recs = o["records"].to<JsonArray>();
      struct Ctx { JsonArray a; int n; };
      Ctx ctx{recs, 0};
      const wmbus::DecodeResult pr = wmbus::parseRecords(
          data + apl, data_len - apl,
          [](const wmbus::Record& rec, void* cp) {
            Ctx& c = *static_cast<Ctx*>(cp);
            if (++c.n > 24) return false;
            JsonObject x = c.a.add<JsonObject>();
            char b[32];
            snprintf(b, sizeof(b), "%02X/%02X", rec.dif, rec.vif);
            x["dif_vif"] = b;
            x["vife"] = rec.vife_count;
            if (rec.vife_count) {
              snprintf(b, sizeof(b), "%02X", rec.vife0);
              x["vife_first"] = b;
            }
            x["storage"] = rec.storage;
            x["tariff"] = rec.tariff;
            x["subunit"] = rec.subunit;
            static const char* const fn[] = {"instantaneous", "maximum", "minimum", "during_error"};
            x["function"] = fn[static_cast<int>(rec.function) & 3];
            x["quantity"] = rec.vif_ext_table ? "extension_or_manufacturer" : wmbus::toString(rec.quantity);
            if (rec.is_date) {
              if (rec.date_valid) {
                if (rec.quantity == wmbus::Quantity::DateTime)
                  snprintf(b, sizeof(b), "%04u-%02u-%02uT%02u:%02u", rec.year, rec.month, rec.day, rec.hour, rec.minute);
                else
                  snprintf(b, sizeof(b), "%04u-%02u-%02u", rec.year, rec.month, rec.day);
                x["value"] = b;
              } else {
                x["value"] = nullptr;
              }
            } else if (rec.has_value) {
              wmbus::formatDecimal(rec.mantissa, rec.exp10, b, sizeof(b));
              x["value"] = b;
              x["unit"] = static_cast<const char*>(rec.unit);
            } else {
              x["value"] = nullptr;
            }
            return true;
          },
          &ctx);
      o["records_status"] = wmbus::toString(pr);
    } else {
      o["records_status"] = ok ? (hd.tpl == wmbus::TplType::Mfct ? "manufacturer_specific" : wmbus::toString(why))
                               : "not_decoded";
    }
    if (ok) {
      // Primary value and additional values as wMBusScope interprets them.
      static wmbus::Reading rd;
      rd = wmbus::decodeReading(data, data_len, hd);
      if (rd.value_from_walk_by || rd.walk_by_encrypted)
        o["qds_walk_by"] = rd.walk_by_encrypted ? "key_required" : "decoded";
      static scanner::ExtrasSnapshot xs;
      toExtrasSnapshot(rd.extras, r.uptime_ms, xs);
      fillExtras(o, xs, r.uptime_ms, false);
    }
  }
  static char hex[wmbus::kMaxRawFrame * 2 + 1];
  hexString(r.raw, r.raw_len, hex, sizeof(hex));
  o["raw_hex"] = hex;
}

static CmdError netResult(const net::Result& r) {
  static char msg[96];
  if (!r.code) return {};
  strlcpy(msg, r.message, sizeof(msg));
  return err(r.code, msg);
}

CmdError dispatch(const char* cmd, JsonObjectConst args, JsonObject data, Transport tr, bool* accepted) {
  auto& app = app::ctx();
  if (accepted) *accepted = false;

  // ---- USB-only commands (physical access required) -------------------
  if (!strcmp(cmd, "auth_show") || !strcmp(cmd, "auth_rotate_token") || !strcmp(cmd, "auth_rotate_ap_password")) {
    if (tr != Transport::Serial) return err("forbidden", "only available via USB serial");
    if (!strcmp(cmd, "auth_rotate_token") && !core::authRotateToken()) return err("storage_error", "NVS write failed");
    if (!strcmp(cmd, "auth_rotate_ap_password") && !core::authRotateApPassword())
      return err("storage_error", "NVS write failed");
    // Secrets leave the device only here, over the local USB cable.
    data["api_token"] = core::authApiToken();
    data["ap_password_generated"] = core::authApPassword();
    data["note"] = "secret values - do not log or share";
    return {};
  }

  if (!strcmp(cmd, "access")) {
    data["mode"] = core::toString(core::authAccessMode());
    data["token_auth"] = core::kTokenAuthEnabled;
    JsonArray p = data["token_required_for"].to<JsonArray>();
    if (core::kTokenAuthEnabled)
      for (const char* c : {"network_set", "network_confirm", "network_rollback", "network_reset", "network_roaming_set", "restart", "ota_install", "access_set",
                            "meter_key_set", "meter_key_clear", "hardware_set", "hardware_test", "hardware_discard",
                            "hardware_reset", "hardware_sd_set"})
        p.add(c);
    data["note"] = !core::kTokenAuthEnabled ? "token authentication is switched off in this firmware (local network only)"
                   : core::authAccessMode() == core::AccessMode::Open
                       ? "open: no token needed in the local network except for the listed actions"
                       : "token: every API call requires the bearer token";
    return {};
  }
  if (!strcmp(cmd, "access_set")) {
    if (!core::kTokenAuthEnabled) return err("not_supported", "token authentication is switched off in this firmware");
    const char* m = args["mode"] | "";
    core::AccessMode mode;
    if (!strcmp(m, "open")) mode = core::AccessMode::Open;
    else if (!strcmp(m, "token")) mode = core::AccessMode::Token;
    else return err("invalid_argument", "mode must be open|token");
    if (!core::authSetAccessMode(mode)) return err("storage_error", "NVS write failed");
    data["mode"] = core::toString(mode);
    return {};
  }
  if (!strcmp(cmd, "devices")) {
    uint32_t evicted = 0;
    const size_t nm = scanner::metersSnapshot(g_meter_snap, scanner::metersCapacity());
    const uint32_t now = nowMs();
    fillDiscovery(data);
    data["evicted"] = evicted;
    data["note"] = "RAM only, cleared at reboot; filled only during a device search (D69); values only from unencrypted telegrams";
    // Paginated: a full table as one JSON document would not fit the heap.
    const uint32_t offset = args["offset"] | 0u;
    // Without PSRAM 8 per page keeps the JSON around 4-5 KB: with the
    // identification fields of 0.9.0, 16 per page aborted the web server
    // (heap, 2026-12-02). The page size comes from the memory plan.
    if (!g_dev_snap_cap) return err("low_memory", "page buffer not allocated");
    uint32_t limit = args["limit"] | 8u;
    if (limit == 0 || limit > g_dev_snap_cap) limit = g_dev_snap_cap;
    size_t n = 0;
    const size_t got = scanner::discoverySnapshot(g_dev_snap, offset, limit, n, evicted);
    data["total"] = n;
    data["offset"] = offset;
    JsonArray a = data["devices"].to<JsonArray>();
    char t[12];
    for (size_t i = 0; i < got; ++i) {
      const scanner::DeviceEntry& d = g_dev_snap[i];
      JsonObject o = a.add<JsonObject>();
      char id[9];
      snprintf(id, sizeof(id), "%02X%02X%02X%02X", d.id_bcd[3], d.id_bcd[2], d.id_bcd[1], d.id_bcd[0]);
      o["id"] = id;
      char man[4];
      if (wmbus::decodeManufacturer(d.m_field, man)) o["manufacturer"] = man;
      else o["manufacturer"] = nullptr;
      if (!man[0]) {
        snprintf(t, sizeof(t), "0x%04X", d.m_field);
        o["manufacturer_code"] = t;
      }
      o["version"] = d.version;
      snprintf(t, sizeof(t), "0x%02X", d.device_type);
      o["device_type"] = t;
      o["device_type_name"] = wmbus::mediumName(d.m_field, d.device_type);
      o["mode"] = scanner::toString(static_cast<scanner::RxMode>(d.mode));
      if (d.security_mode >= 0) o["security_mode"] = d.security_mode; else o["security_mode"] = nullptr;
      // encrypted: true/false only if the header (or the walk-by block) says
      // so; proprietary formats stay null ("unknown").
      const auto sec = static_cast<wmbus::Security>(d.security);
      if (d.count && d.security_mode >= 0 && d.security_mode != 0 && d.encrypted_blocks != 0) o["encrypted"] = true;
      else if (sec == wmbus::Security::Encrypted || sec == wmbus::Security::Unsupported ||
               sec == wmbus::Security::Scrambled)
        o["encrypted"] = true;
      else if (sec == wmbus::Security::None || sec == wmbus::Security::Descrambled) o["encrypted"] = false;
      else o["encrypted"] = nullptr;
      fillSecurity(o, d.security);
      fillIdentity(o, d.ident_m, d.ident_version, d.ident_type, d.driver, true,
                   d.ident_m != (d.m_field & 0x7FFF) || d.ident_version != d.version || d.ident_type != d.device_type);
      if (d.has_status) {  // TPL status byte; decoded form via /telegrams (own meters)
        snprintf(t, sizeof(t), "0x%02X", d.tpl_status);
        o["status_byte"] = t;
      }
      o["count"] = d.count;
      o["crc_fail"] = d.crc_fail;
      o["last_seen_ms_ago"] = now - d.last_ms;
      if (d.iv_min_ms) o["interval_min_ms"] = d.iv_min_ms; else o["interval_min_ms"] = nullptr;
      o["rssi_dbm"] = d.rssi_last_x2 / 2.0;
      o["rssi_min_dbm"] = d.rssi_min_x2 / 2.0;
      o["rssi_max_dbm"] = d.rssi_max_x2 / 2.0;
      fillValue(o, d.value, now);
      bool own = false;
      for (size_t k = 0; k < nm && !own; ++k)
        own = !strcmp(g_meter_snap[k].cfg.id, id) &&
              (!g_meter_snap[k].cfg.manufacturer[0] || !strcmp(g_meter_snap[k].cfg.manufacturer, man));
      o["own"] = own;
    }
    return {};
  }
  if (!strcmp(cmd, "meter_key_set")) {
    // Write-only: the key is never echoed, logged or returned.
    const char* id = argStr(args, "id");
    const char* hex = argStr(args, "key");
    uint8_t key[16];
    bool ok = hex && strlen(hex) == 32;
    for (int i = 0; ok && i < 16; ++i) {
      auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      const int a = nib(hex[2 * i]), b = nib(hex[2 * i + 1]);
      ok = a >= 0 && b >= 0;
      key[i] = static_cast<uint8_t>((a << 4) | b);
    }
    if (!ok) {
      wmbus::secureZero(key, sizeof(key));
      return err("invalid_argument", "key must be 32 hex digits (AES-128)");
    }
    const CmdError e = meterResult(scanner::metersSetKey(id, key));
    wmbus::secureZero(key, sizeof(key));
    if (e.code) return e;
    data["id"] = id;
    data["key_set"] = true;
    data["note"] = "key stored (write-only); used to decrypt this meter's telegrams (OMS mode 5, QUNDIS walk-by)";
    return {};
  }
  if (!strcmp(cmd, "meter_key_clear")) {
    const CmdError e = meterResult(scanner::metersClearKey(argStr(args, "id")));
    if (e.code) return e;
    data["id"] = argStr(args, "id");
    data["key_set"] = false;
    return {};
  }
  if (!strcmp(cmd, "catalog")) {
    data["manufacturers"] = wmbus::manufacturerCount();
    data["families"] = wmbus::familyCount();
    data["models"] = wmbus::modelCount();
    data["source"] = "wmbusmeters detection data (facts) + DLMS FLAG manufacturer list (CC0); docs/COMPATIBILITY.md";
    JsonArray dr = data["drivers"].to<JsonArray>();
    for (uint8_t i = 0; i < static_cast<uint8_t>(wmbus::Driver::Count); ++i) {
      JsonObject x = dr.add<JsonObject>();
      x["id"] = wmbus::toString(static_cast<wmbus::Driver>(i));
      x["name"] = wmbus::driverDescription(static_cast<wmbus::Driver>(i));
    }
    JsonArray cl = data["classes"].to<JsonArray>();
    for (uint8_t i = 0; i < static_cast<uint8_t>(wmbus::DeviceClass::Count); ++i)
      cl.add(wmbus::toString(static_cast<wmbus::DeviceClass>(i)));
    JsonObject lv = data["support_levels"].to<JsonObject>();
    lv["1"] = "manufacturer known";
    lv["2"] = "device type recognised";
    lv["3"] = "model identified";
    lv["4"] = "decoder implemented";
    lv["5"] = "decoder tested with reference telegrams";
    lv["6"] = "decoder verified with real hardware";
    uint16_t per[7] = {0};
    for (size_t i = 0; i < wmbus::familyCount(); ++i) per[wmbus::familyAt(i).level % 7]++;
    JsonObject fl = data["families_per_level"].to<JsonObject>();
    for (int i = 3; i <= 6; ++i) fl[String(i)] = per[i];
    JsonArray enc = data["encryption_states"].to<JsonArray>();
    for (const char* s : {"none", "key_missing", "decrypted", "decryption_failed", "method_not_supported", "unknown",
                          "scrambled", "descrambled"})
      enc.add(s);
    JsonArray sm = data["decryption_supported"].to<JsonArray>();
    sm.add("oms_mode5_aes128_cbc");
    sm.add("qundis_walk_by_aes128_cbc");
    sm.add("diehl_prios_own_meters_only");  // D61
    return {};
  }
  if (!strcmp(cmd, "catalog_manufacturers")) {
    const char* q = argStr(args, "q");
    const uint32_t offset = args["offset"] | 0u;
    uint32_t limit = args["limit"] | 50u;
    if (limit == 0 || limit > 100) limit = 100;
    auto ciContains = [](const char* hay, const char* needle) {
      if (!needle || !*needle) return true;
      const size_t n = strlen(needle);
      for (const char* p = hay; *p; ++p)
        if (strncasecmp(p, needle, n) == 0) return true;
      return false;
    };
    JsonArray a = data["manufacturers"].to<JsonArray>();
    uint32_t matched = 0;
    for (size_t i = 0; i < wmbus::manufacturerCount(); ++i) {
      uint16_t m;
      const char* name;
      wmbus::manufacturerAt(i, m, name);
      char code[4];
      wmbus::decodeManufacturer(m, code);
      if (!ciContains(code, q) && !ciContains(name, q)) continue;
      if (matched++ < offset || a.size() >= limit) continue;
      JsonObject x = a.add<JsonObject>();
      x["code"] = code;
      char t[8];
      snprintf(t, sizeof(t), "0x%04X", m);
      x["m_field"] = t;
      x["name"] = name;
    }
    data["total"] = matched;
    data["offset"] = offset;
    return {};
  }
  if (!strcmp(cmd, "catalog_families")) {
    const char* cls = argStr(args, "class");
    const char* man = argStr(args, "manufacturer");
    const char* q = argStr(args, "q");
    const uint32_t min_level = args["min_level"] | 0u;
    const uint32_t offset = args["offset"] | 0u;
    uint32_t limit = args["limit"] | 15u;
    if (limit == 0 || limit > 15) limit = 15;  // keeps the JSON below ~6 KB
    const uint16_t mf = man ? wmbus::encodeManufacturer(man) : 0;
    JsonArray a = data["families"].to<JsonArray>();
    uint32_t matched = 0;
    for (size_t i = 0; i < wmbus::familyCount(); ++i) {
      const wmbus::FamilyRow& f = wmbus::familyAt(i);
      if (cls && *cls && strcmp(cls, wmbus::toString(static_cast<wmbus::DeviceClass>(f.cls)))) continue;
      if (f.level < min_level) continue;
      if (q && *q && !strcasestr(f.model, q) && !strcasestr(f.id, q) && !strcasestr(f.brand, q)) continue;
      if (mf) {
        bool hit = false;
        for (size_t k = 0; k < wmbus::modelCount() && !hit; ++k)
          hit = wmbus::modelAt(k).family == i && wmbus::modelAt(k).m == mf;
        if (!hit) continue;
      }
      if (matched++ < offset || a.size() >= limit) continue;
      JsonObject x = a.add<JsonObject>();
      x["id"] = static_cast<const char*>(f.id);
      x["model"] = f.model;
      x["brand"] = f.brand;
      x["class"] = wmbus::toString(static_cast<wmbus::DeviceClass>(f.cls));
      x["driver"] = wmbus::toString(static_cast<wmbus::Driver>(f.driver));
      x["support_level"] = f.level;
      x["reference_telegrams"] = f.ref_tests;
      JsonArray mv = x["detect"].to<JsonArray>();
      for (size_t k = 0; k < wmbus::modelCount(); ++k) {
        const wmbus::ModelRow& r = wmbus::modelAt(k);
        if (r.family != i) continue;
        char code[4], t[16];
        wmbus::decodeManufacturer(r.m, code);
        if (r.version_any) snprintf(t, sizeof(t), "%s,*,%02X", code, r.type);
        else snprintf(t, sizeof(t), "%s,%02X,%02X", code, r.version, r.type);
        mv.add(t);
      }
    }
    data["total"] = matched;
    data["offset"] = offset;
    return {};
  }
  if (!strcmp(cmd, "catalog_lookup")) {
    // manufacturer: 3 letters; version/type: hex ("1A", "0x1A") or decimal number
    const char* man = argStr(args, "manufacturer");
    const uint16_t m = man ? wmbus::encodeManufacturer(man) : 0;
    auto num = [&](const char* k, long& out) {
      if (args[k].is<int>()) { out = args[k].as<int>(); return true; }
      const char* s = argStr(args, k);
      if (!s || !*s) return false;
      char* end = nullptr;
      out = strtol(s, &end, 16);
      return end && *end == 0;
    };
    long v = -1, t = -1;
    if (!m || !num("version", v) || !num("type", t) || v < 0 || v > 255 || t < 0 || t > 255)
      return err("invalid_argument", "manufacturer (3 letters), version and type (hex) required");
    data["manufacturer"] = man;
    fillIdentity(data, m, static_cast<uint8_t>(v), static_cast<uint8_t>(t), 0);
    return {};
  }
  if (!strcmp(cmd, "devices_clear")) {
    scanner::discoveryClear();
    data["cleared"] = true;
    fillDiscovery(data);
    return {};
  }
  if (!strcmp(cmd, "discovery_set")) {
    // D69: {"mode":"scan","minutes":30} | {"mode":"continuous"} | {"mode":"off"};
    // {"enabled":true|false} (before D69) means continuous|off.
    scanner::DiscoveryMode m;
    uint32_t minutes = 0;
    const char* ms = args["mode"] | "";
    if (*ms) {
      if (!strcmp(ms, "off")) m = scanner::DiscoveryMode::Off;
      else if (!strcmp(ms, "continuous")) m = scanner::DiscoveryMode::Continuous;
      else if (!strcmp(ms, "scan")) m = scanner::DiscoveryMode::Scan;
      else return err("invalid_argument", "mode must be off|scan|continuous");
    } else if (args["enabled"].is<bool>()) {
      m = args["enabled"].as<bool>() ? scanner::DiscoveryMode::Continuous : scanner::DiscoveryMode::Off;
    } else {
      return err("invalid_argument", "mode (off|scan|continuous) required");
    }
    if (m == scanner::DiscoveryMode::Scan) {
      minutes = args["minutes"] | 30u;
      if (minutes < 1 || minutes > 240) return err("invalid_argument", "minutes: 1..240");
    }
    if (!scanner::discoverySetMode(m, minutes * 60UL))
      return err("low_memory", "not enough memory for the device list, retry");
    fillDiscovery(data);
    return {};
  }
  if (!strcmp(cmd, "health")) {
    const auto s = scanner::radioStatus();
    const auto& c = scanner::counters();
    JsonArray w = data["warnings"].to<JsonArray>();
    JsonArray e = data["errors"].to<JsonArray>();
    JsonArray info = data["info"].to<JsonArray>();  // normal conditions, do not degrade status
    const bool configured = board::radioConfigured();  // false: self-built hardware before its setup
    if (!configured) w.add("radio_not_configured");
    else if (!app.hw.radio.family_ok) e.add("radio_not_detected");
    if (app.safe_mode) e.add("safe_mode_after_crashes");
    if (s.state == scanner::RadioState::Error) e.add("radio_error");
    if (configured && s.state == scanner::RadioState::Stopped) w.add("scan_stopped");
    if (c.queue_drops.load()) w.add("radio_queue_drops");
    // One overrun costs one telegram. A single old one (typically a flash
    // write that stalled both cores) is only a note; a recent one or a share
    // above 0.1 % of the frames is a warning (2026-12-11).
    if (const uint32_t n = c.fifo_overruns.load()) {
      const int64_t ago = fifoOverrunAgoMs();
      const uint32_t frames = c.frames_complete.load();
      const bool recent = ago >= 0 && ago < 3600000;
      const bool frequent = static_cast<uint64_t>(n) * 1000 > frames;
      (recent || frequent ? w : info).add("fifo_overruns");
      JsonObject f = data["fifo_overruns"].to<JsonObject>();
      f["count"] = n;
      f["frames"] = frames;
      if (ago >= 0) f["last_ago_ms"] = ago;
      else f["last_ago_ms"] = nullptr;
    }
    // The RAM ring keeps the newest 32 own telegrams; overwriting older ones
    // is normal in continuous operation (was a false "degraded" until 0.5.2).
    if (c.ring_overwrites.load()) info.add("telegram_ring_overwrites");
    if (mqtt::disconnectedForMs() >= 5UL * 60UL * 1000UL) w.add("mqtt_disconnected");
    if (!net::timeSynced()) w.add("time_not_synced");
    if (ESP.getMinFreeHeap() < 30000) w.add("low_heap");
    // Stack reserve: a task below 768 bytes free is close to an overflow
    // (async_tcp crashed on /costs with 6 KB, 2026-12-11).
    {
      JsonArray ls;
      auto check = [&](const char* name, uint32_t free_bytes) {
        if (free_bytes == 0 || free_bytes >= 768) return;
        if (ls.isNull()) {
          w.add("low_stack");
          ls = data["low_stack_tasks"].to<JsonArray>();
        }
        ls.add(name);
      };
      check("radio", scanner::radioTaskStackFree());
      check("processor", scanner::processorTaskStackFree());
      for (const char* n : {"loopTask", "async_tcp", "serial_api", "ws_pub", "mqtt", "modbus", "net", "oled", "tiT", "wifi"})
        if (TaskHandle_t h = xTaskGetHandle(n)) check(n, uxTaskGetStackHighWaterMark(h));
    }
    data["status"] = e.size() ? "error" : (w.size() ? "degraded" : "ok");
    return {};
  }
  if (!strcmp(cmd, "capabilities")) {
    data["board_profile"] = board::profile().id;
    data["radio_chip"] = board::profile().radio_family;
    data["radio_detected"] = app.hw.radio.family_ok;
    JsonArray a = data["radio_profiles"].to<JsonArray>();
    for (size_t i = 0; i < radio::kProfileCount; ++i) {
      JsonObject p = a.add<JsonObject>();
      p["id"] = radio::kProfiles[i].id;
      p["modes"] = radio::kProfiles[i].modes;
      p["supported"] = profileSupported(radio::kProfiles[i]) && app.hw.radio.family_ok;
    }
    JsonObject m = data["modes"].to<JsonObject>();
    m["C1"] = "supported";
    m["T1"] = "supported";
    m["S1"] = "not_implemented";
    m["transmit"] = "never";  // RX-only by design
    JsonObject i = data["interfaces"].to<JsonObject>();
    i["usb_serial_ndjson"] = true;
    i["http_api"] = true;
    i["websocket"] = true;
    i["oled"] = app.hw.oled_present;
    i["display_settings"] = true;  // /display: pages, on-time, night mode, button, custom hardware
    i["status_led"] = true;        // /led: patterns, brightness, night, custom GPIO, "find device"
#ifdef MS_BOARD_CUSTOM
    i["hardware_settings"] = true;  // /hardware: radio chip and pins, pins of the SD card
#else
    i["hardware_settings"] = false;
#endif
    i["sd_logging"] = board::profile().sd_cs >= 0;
    i["history"] = board::profile().sd_cs >= 0;  // daily/monthly consumption from the SD card
    i["email_reports"] = true;
    i["mqtt"] = true;
    i["mqtt_tls"] = false;
    i["home_assistant_discovery"] = true;
    i["ota"] = false;
    i["payload_decoding_on_device"] = true;  // unencrypted EN 13757-3 records
    // Phase 1 (0.9.2): detected hardware and every feature with state/reason.
    // The booleans above stay for older clients.
    fillCapabilityHardware(data["hardware"].to<JsonObject>());
    fillCapabilityFeatures(data["features"].to<JsonObject>());
    fillCapabilityResources(data["resources"].to<JsonObject>());
    return {};
  }
  if (!strcmp(cmd, "selftest")) {
    // Non-destructive: radio register read via the radio task, FS, heap.
    static scanner::RegDump d;
    const bool radio_ok = scanner::requestRegDump(d) && d.snap.alive;
    data["radio_task_responds"] = radio_ok;
    data["radio_opmode"] = d.valid ? d.snap.mode : -1;
    data["web_ui_embedded"] = webAssetsCount() > 0;
    data["heap_free"] = ESP.getFreeHeap();
    data["heap_min_free"] = ESP.getMinFreeHeap();
    data["result"] = radio_ok ? "pass" : "fail";
    return {};
  }
  if (!strcmp(cmd, "logs")) {
    const uint32_t after = args["after_seq"] | 0u;
    uint32_t limit = args["limit"] | 24u;
    if (limit == 0 || limit > 24) limit = 24;
    const size_t n = core::logRingQuery(after, g_log_snap, limit);
    data["newest_seq"] = core::logRingNewest();
    JsonArray a = data["items"].to<JsonArray>();
    for (size_t i = 0; i < n; ++i) {
      JsonObject e = a.add<JsonObject>();
      e["seq"] = g_log_snap[i].seq;
      e["uptime_ms"] = g_log_snap[i].uptime_ms;
      e["level"] = g_log_snap[i].level;
      e["msg"] = g_log_snap[i].msg;
    }
    return {};
  }
  if (!strcmp(cmd, "telegram_get")) {
    static scanner::TelegramRecord rec;
    const uint32_t seq = args["seq"] | 0u;
    if (!scanner::storeGet(seq, rec)) return err("not_found", "telegram no longer in ring buffer");
    fillTelegram(data, rec, true);
    return {};
  }
  if (app.safe_mode && !strncmp(cmd, "network", 7)) {
    return err("unavailable", "network is disabled in safe mode (repeated crashes); restart to leave safe mode");
  }
  if (!strcmp(cmd, "network")) {
    net::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "network_set")) {
    const CmdError e = netResult(net::applyCandidate(args));
    if (e.code) return e;
    if (accepted) *accepted = true;
    net::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "network_confirm")) {
    const CmdError e = netResult(net::confirm());
    if (e.code) return e;
    data["confirmed"] = true;
    return {};
  }
  if (!strcmp(cmd, "network_rollback")) {
    const CmdError e = netResult(net::rollback());
    if (e.code) return e;
    if (accepted) *accepted = true;
    data["rollback"] = "started";
    return {};
  }
  if (!strcmp(cmd, "network_reset")) {
    // Sensitive: requires an explicit confirmation word in the request.
    const char* c = args["confirm"] | "";
    if (strcmp(c, "RESET")) return err("confirmation_required", "send {\"confirm\":\"RESET\"}");
    net::resetNetwork();
    data["reset"] = "started";
    data["note"] = "meters and radio settings are not affected";
    return {};
  }
  if (!strcmp(cmd, "network_roaming_set")) {
    // Move to a stronger access point of the same network (mesh, D60). Off by default.
    if (!args["enabled"].is<bool>()) return err("invalid_argument", "enabled must be true or false");
    const CmdError e = netResult(net::setRoaming(args["enabled"].as<bool>()));
    if (e.code) return e;
    net::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "network_roaming_check")) {
    const CmdError e = netResult(net::roamingCheck());
    if (e.code) return e;
    if (accepted) *accepted = true;
    data["check"] = "started";
    return {};
  }
  if (!strcmp(cmd, "network_scan")) {
    const uint32_t id = net::startScan();
    if (id == 0) return err("busy", "scan already running");
    if (accepted) *accepted = true;
    data["job_id"] = id;
    return {};
  }
  if (!strcmp(cmd, "job")) {
    const uint32_t id = args["id"] | 0u;
    if (!net::fillScanJob(id, data) && !mqtt::fillTestJob(id, data) && !display::fillScanJob(id, data) &&
        !storage::fillJob(id, data) && !mail::fillJob(id, data) && !backup::fillJob(id, data))
      return err("not_found", "unknown job");
    return {};
  }
  if (!strcmp(cmd, "mqtt")) {
    mqtt::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "modbus")) {
    modbus::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "modbus_set")) {
    if (app.safe_mode) return err("unavailable", "safe mode: Modbus is disabled");
    const modbus::Result r = modbus::applyConfig(args);
    if (r.code) return err(r.code, r.message);
    modbus::fillStatus(data);
    return {};
  }
  // Configuration backup (D65): jobs; upload and download only over HTTP.
  if (!strcmp(cmd, "backup")) {
    backup::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "backup_export") || !strcmp(cmd, "backup_inspect") || !strcmp(cmd, "backup_restore")) {
    backup::Result r;
    const uint32_t id = !strcmp(cmd, "backup_export")    ? backup::startExport(args, r)
                        : !strcmp(cmd, "backup_inspect") ? backup::startInspect(args, r)
                                                         : backup::startRestore(args, r);
    if (!id) return err(r.code, r.message);
    data["job_id"] = id;
    if (accepted) *accepted = true;
    return {};
  }
  if (!strcmp(cmd, "backup_discard")) {
    const backup::Result r = backup::discardUpload();
    if (r.code) return err(r.code, r.message);
    data["discarded"] = true;
    return {};
  }
  if (!strcmp(cmd, "display")) {
    display::fillStatus(data, (args["gpio"] | 1) != 0);  // ?gpio=0: without the GPIO overview
    return {};
  }
  if (!strcmp(cmd, "display_set") || !strcmp(cmd, "display_action") || !strcmp(cmd, "display_scan")) {
    if (app.safe_mode) return err("unavailable", "safe mode: display is disabled");
    if (!strcmp(cmd, "display_set")) {
      const display::Result r = display::applyConfig(args);
      if (r.code) return err(r.code, r.message);
      display::fillStatus(data);
      return {};
    }
    if (!strcmp(cmd, "display_action")) {
      const display::Result r = display::action(argStr(args, "action"));
      if (r.code) return err(r.code, r.message);
      data["action"] = argStr(args, "action");
      return {};
    }
    display::Result r;
    const uint32_t id = display::startScan(args, r);
    if (!id) return err(r.code, r.message);
    data["job_id"] = id;
    if (accepted) *accepted = true;
    return {};
  }
  if (!strcmp(cmd, "hardware")) {
    board::customFillStatus(data, (args["gpio"] | 0) != 0);  // ?gpio=1: with the GPIO overview
    return {};
  }
  if (!strcmp(cmd, "hardware_discard")) {
    const board::HwResult r = board::customDiscard();
    if (r.code) return err(r.code, r.message);
    board::customFillStatus(data, false);
    return {};
  }
  if (!strcmp(cmd, "hardware_set") || !strcmp(cmd, "hardware_test") || !strcmp(cmd, "hardware_reset") ||
      !strcmp(cmd, "hardware_sd_set")) {
    bool restart = false;
    const board::HwResult r = !strcmp(cmd, "hardware_set")    ? board::customSet(args, data, restart)
                              : !strcmp(cmd, "hardware_test") ? board::customTest(data, restart)
                              : !strcmp(cmd, "hardware_reset") ? board::customReset(data, restart)
                                                               : board::customSetSd(args, data, restart);
    if (r.code) return err(r.code, r.message);
    if (restart) scheduleRestart(500);  // after the response has been sent
    return {};
  }
  if (!strcmp(cmd, "power")) {
    power::fill(data, false);
    return {};
  }
  if (!strcmp(cmd, "led")) {
    led::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "led_set")) {
    const led::Result r = led::applyConfig(args);
    if (r.code) return err(r.code, r.message);
    led::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "led_action")) {
    const led::Result r = led::action(argStr(args, "action"));
    if (r.code) return err(r.code, r.message);
    data["action"] = argStr(args, "action");
    return {};
  }
  if (!strcmp(cmd, "mqtt_set") || !strcmp(cmd, "mqtt_test")) {
    if (app.safe_mode) return err("unavailable", "safe mode: MQTT is disabled");
    if (!strcmp(cmd, "mqtt_set")) {
      const mqtt::Result r = mqtt::applyConfig(args);
      if (r.code) return err(r.code, r.message);
      mqtt::fillStatus(data);
      return {};
    }
    mqtt::Result r;
    const uint32_t id = mqtt::startTest(args, r);
    if (!id) return err(r.code, r.message);
    data["job_id"] = id;
    if (accepted) *accepted = true;
    return {};
  }
  if (!strcmp(cmd, "storage")) {
    storage::fillStatus(data["sd"].to<JsonObject>());
    data["ram_ring"]["capacity"] = scanner::storeCapacity();
    uint32_t o, n;
    scanner::storeRange(o, n);
    data["ram_ring"]["oldest_seq"] = o;
    data["ram_ring"]["newest_seq"] = n;
    core::fillFlashWear(data["flash_wear"].to<JsonObject>());
    data["logging"] = !storage::mounted() ? "ram_only" : (strcmp(storage::medium(), "flash") ? "ram_and_sd" : "ram_and_flash");
    return {};
  }
  if (app.safe_mode && (!strcmp(cmd, "storage_set") || !strcmp(cmd, "storage_action") || !strcmp(cmd, "storage_format"))) {
    return err("unavailable", "safe mode: storage logging is disabled");
  }
  if (!strcmp(cmd, "storage_set")) {
    const storage::Result r = storage::applyConfig(args);
    if (r.code) return err(r.code, r.message);
    storage::fillStatus(data["sd"].to<JsonObject>());
    return {};
  }
  if (!strcmp(cmd, "storage_action")) {
    const storage::Result r = storage::action(args["action"] | "");
    if (r.code) return err(r.code, r.message);
    data["requested"] = args["action"] | "";
    return {};
  }
  if (!strcmp(cmd, "storage_format")) {
    storage::Result r;
    const uint32_t id = storage::startFormat(args, r);
    if (!id) return err(r.code, r.message);
    data["job_id"] = id;
    if (accepted) *accepted = true;
    return {};
  }
  if (!strcmp(cmd, "storage_files")) {
    const storage::Result r = storage::listFiles(args["dir"] | "", data);
    if (r.code) return err(r.code, r.message);
    return {};
  }
  if (!strcmp(cmd, "history")) {
    const char* mid = argStr(args, "meter_id");
    char key[9];
    if (mid && scanner::metersPointKey(mid, key)) mid = key;  // the history of the measuring point (D67)
    const storage::Result r = storage::fillHistory(mid, args["resolution"] | "day", args["count"] | 0u, data);
    if (r.code) return err(r.code, r.message);
    return {};
  }
  if (!strcmp(cmd, "mail")) {
    mail::fillStatus(data);
    return {};
  }
  if (app.safe_mode && (!strcmp(cmd, "mail_set") || !strcmp(cmd, "mail_test") || !strcmp(cmd, "mail_send"))) {
    return err("unavailable", "safe mode: e-mail is disabled");
  }
  if (!strcmp(cmd, "mail_set")) {
    const mail::Result r = mail::applyConfig(args);
    if (r.code) return err(r.code, r.message);
    mail::fillStatus(data);
    return {};
  }
  if (!strcmp(cmd, "mail_test") || !strcmp(cmd, "mail_send")) {
    mail::Result r;
    const uint32_t id = !strcmp(cmd, "mail_test") ? mail::startTest(args, r) : mail::sendNow(args["report"] | "", r);
    if (!id) return err(r.code, r.message);
    data["job_id"] = id;
    if (accepted) *accepted = true;
    return {};
  }

  if (!strcmp(cmd, "ping")) {
    data["pong"] = true;
    data["boot_id"] = core::bootId();
    return {};
  }
  if (!strcmp(cmd, "system")) {
    core::fillSystem(data);
    return {};
  }
  if (!strcmp(cmd, "status")) {
    data["app_state"] = app::toString(app.state);
    data["safe_mode"] = app.safe_mode;
    data["boot_id"] = core::bootId();
    data["uptime_ms"] = nowMs();
    fillScanStatus(data["scan"].to<JsonObject>());
    JsonObject n = data["network"].to<JsonObject>();
    n["sta_connected"] = net::staConnected();
    n["ap_active"] = net::apActive();
    n["time_synced"] = net::timeSynced();
    // 0.9.2: the web UI starts with /status alone (no /system, /network).
    n["transaction_state"] = net::transactionState();
    data["board_name"] = board::profile().name;
    data["mqtt"]["state"] = mqtt::stateString();
    power::fill(data["power"].to<JsonObject>(), true);  // 1.0.0-beta.7: battery of the device
    data["heap_free"] = ESP.getFreeHeap();
    data["heap_min_free"] = ESP.getMinFreeHeap();
    // Byte-addressable heap (without IRAM): the limit that matters for buffers.
    data["heap_8bit_min_free"] = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    return {};
  }
  if (!strcmp(cmd, "diagnostics")) {
    core::fillSystem(data["system"].to<JsonObject>());
    core::fillHardware(data["hardware"].to<JsonObject>(), app.hw);
    core::fillInventory(data["hardware"]["inventory"].to<JsonObject>(), app.inv);
    fillCounters(data["counters"].to<JsonObject>());
    JsonObject st = data["task_stack_free_bytes"].to<JsonObject>();
    st["radio"] = scanner::radioTaskStackFree();
    st["processor"] = scanner::processorTaskStackFree();
    st["current"] = uxTaskGetStackHighWaterMark(nullptr);
    for (const char* n : {"loopTask", "async_tcp", "serial_api", "ws_pub", "mqtt", "modbus", "net", "oled", "tiT", "wifi"})
      if (TaskHandle_t h = xTaskGetHandle(n)) st[n] = uxTaskGetStackHighWaterMark(h);
    JsonObject ac = data["api"].to<JsonObject>();
    ac["http_requests"] = g_api_counters.http_requests;
    ac["http_errors"] = g_api_counters.http_errors;
    ac["auth_failures"] = core::authFailures();
    ac["rate_limited"] = g_api_counters.rate_limited;
    ac["ws_clients"] = g_api_counters.ws_clients;
    ac["ws_events_sent"] = g_api_counters.ws_events_sent;
    ac["ws_events_dropped"] = g_api_counters.ws_events_dropped;
    ac["low_memory_rejects"] = g_api_counters.low_memory_rejects;
    data["heap_max_alloc"] = ESP.getMaxAllocHeap();
    heapwatch::fill(data["heap_watch"].to<JsonObject>());
    return {};
  }
  if (!strcmp(cmd, "stats")) {
    fillCounters(data["counters"].to<JsonObject>());
    fillRssiHistograms(data["rssi_at_sync"].to<JsonObject>());
    if (int32_t hz = 0; board::radioConfigured() && radio::boardDriver().freqOffsetHz(hz))
      fillFreqOffsets(data["freq_offset"].to<JsonObject>());
    fillScanStatus(data["scan"].to<JsonObject>());
    uint32_t oldest, newest;
    scanner::storeRange(oldest, newest);
    data["ring"]["oldest_seq"] = oldest;
    data["ring"]["newest_seq"] = newest;
    data["ring"]["capacity"] = scanner::storeCapacity();
    data["heap_min_free"] = ESP.getMinFreeHeap();
    return {};
  }
  if (!strcmp(cmd, "scan_start")) {
    if (!board::radioConfigured()) return err("hardware_error", "radio not configured: set chip and pins first (/hardware)");
    if (!app.hw.radio.family_ok) return err("hardware_error", "radio not detected");
    if (!scanner::requestStart()) return err("busy", "radio task did not confirm");
    fillScanStatus(data);
    return {};
  }
  if (!strcmp(cmd, "scan_stop")) {
    if (!scanner::requestStop()) return err("busy", "radio task did not confirm");
    fillScanStatus(data);
    return {};
  }
  if (!strcmp(cmd, "scan_status")) {
    fillScanStatus(data);
    return {};
  }
  if (!strcmp(cmd, "radio_profiles")) {
    JsonArray a = data["profiles"].to<JsonArray>();
    for (size_t i = 0; i < radio::kProfileCount; ++i) fillProfile(a.add<JsonObject>(), radio::kProfiles[i]);
    data["default"] = radio::defaultProfile().id;
    return {};
  }
  if (!strcmp(cmd, "radio")) {
    const scanner::RadioStatus s = scanner::radioStatus();
    if (s.profile) fillProfile(data["active"].to<JsonObject>(), *s.profile);
    const scanner::RadioSettings saved = scanner::loadRadioSettings();
    data["saved"]["profile"] = static_cast<const char*>(saved.profile->id);
    data["saved"]["autostart"] = saved.autostart;
    data["state"] = scanner::toString(s.state);
    return {};
  }
  if (!strcmp(cmd, "radio_regs")) {
    static scanner::RegDump d;
    if (!scanner::requestRegDump(d)) return err("busy", "radio task did not respond");
    const radio::DriverInfo& di = radio::boardDriver().info();
    data["family"] = di.family;
    static char hex[sizeof(d.snap.data) * 2 + 1];
    if (!strcmp(di.family, "SX1276") && d.snap.len == 0x45) {
      // Field names unchanged since 0.5: registers 0x00..0x43 plus 0x5D.
      hexString(d.snap.data, 0x44, hex, sizeof(hex));
      data["regs_0x00_0x43"] = hex;
      data["reg_0x5d"] = d.snap.data[0x44];
    } else {
      hexString(d.snap.data, d.snap.len, hex, sizeof(hex));
      data["regs"] = hex;
    }
    if (!strcmp(di.family, "CC1101")) {  // readable values for remote diagnosis
      data["marcstate"] = d.snap.mode;   // 13 = RX
      data["alive"] = d.snap.alive;
    }
    data["uptime_ms"] = d.uptime_ms;
    const radio::ArmFailure af = scanner::lastArmFailure();
    data["last_failed_arm"]["irq_flags1"] = af.status;
    data["last_failed_arm"]["opmode"] = af.mode;
    data["last_failed_arm"]["reason"] =
        af.reason == 1 ? "no_pll_lock" : (af.reason == 2 ? "unexpected_opmode" : "none");
    return {};
  }
#if defined(MS_TEST_CC1101) && defined(MS_BOARD_CUSTOM)
  if (!strcmp(cmd, "cc1101_test")) {  // reception tests only, never in a release
    if (args["regs"].is<JsonObjectConst>()) {
      for (auto& v : cc1101::g_override) v = 0;
      for (JsonPairConst kv : args["regs"].as<JsonObjectConst>()) {
        const long r = strtol(kv.key().c_str(), nullptr, 16);
        if (r >= 0 && r < cc1101::kImageLen) cc1101::g_override[r] = 0x100 | (kv.value().as<int>() & 0xFF);
      }
      if (!scanner::requestProfile(scanner::radioStatus().profile)) return err("busy", "radio task did not confirm");
    }
    const radio::Cc1101Test& t = radio::g_cc1101_test;
    data["now_ms"] = millis();
    data["samples"] = t.samples;
    data["events"] = t.events;
    for (uint32_t h : t.hist) data["hist"].add(h);
    const uint32_t since = args["since"] | t.events;
    for (uint32_t i = t.events - since > t.kEvents ? t.events - t.kEvents : since; i < t.events; ++i) {
      const auto& e = t.ev[i % t.kEvents];
      JsonArray a = data["ev"].add<JsonArray>();
      a.add(e.ms); a.add(e.rssi_x2 / 2.0f); a.add(e.freqest); a.add(e.pktstatus);
    }
    data["frames"] = t.frames;
    const uint32_t from = args["since_frame"] | t.frames;
    for (uint32_t i = t.frames - from > t.kEvents ? t.frames - t.kEvents : from; i < t.frames; ++i) {
      const auto& e = t.fr[i % t.kEvents];
      JsonArray a = data["fr"].add<JsonArray>();
      a.add(e.ms); a.add(e.rssi_x2 / 2.0f); a.add(e.offset_khz); a.add(e.mode); a.add(e.len); a.add(e.blocks); a.add(e.bad);
    }
    return {};
  }
#endif
  if (!strcmp(cmd, "radio_set") || !strcmp(cmd, "radio_defaults")) {
    const radio::ProfileParams* p =
        !strcmp(cmd, "radio_defaults") ? &radio::defaultProfile() : radio::findProfile(argStr(args, "profile"));
    if (p == nullptr) return err("invalid_argument", "unknown profile");
    if (!p->implemented) return err("not_supported", "profile not implemented on this firmware");
    if (!radio::boardDriver().supports(*p)) return err("not_supported", "profile not supported by this radio chip");
    if (!scanner::requestProfile(p)) return err("busy", "radio task did not confirm");
    fillScanStatus(data);
    return {};
  }
  if (!strcmp(cmd, "radio_save")) {
    scanner::RadioSettings s = scanner::loadRadioSettings();
    s.profile = scanner::radioStatus().profile;
    if (args["autostart"].is<bool>()) s.autostart = args["autostart"].as<bool>();
    if (!scanner::saveRadioSettings(s)) return err("storage_error", "NVS write failed");
    data["profile"] = s.profile->id;
    data["autostart"] = s.autostart;
    return {};
  }
  if (!strcmp(cmd, "meters_list")) {
    const size_t n = scanner::metersSnapshot(g_meter_snap, scanner::metersCapacity());
    JsonArray a = data["meters"].to<JsonArray>();
    for (size_t i = 0; i < n; ++i) fillMeter(a.add<JsonObject>(), g_meter_snap[i]);
    data["capacity"] = scanner::metersCapacity();
    const auto& c = scanner::counters();
    data["foreign_frames_aggregate"] = c.foreign_frames.load();
    data["discovery_enabled"] = scanner::discoveryEnabled();
    return {};
  }
  if (!strcmp(cmd, "meters_add")) {
    const CmdError e = meterResult(scanner::metersAdd(argStr(args, "id"), argStr(args, "manufacturer"), argStr(args, "name")));
    if (e.code) return e;
    data["added"] = argStr(args, "id");
    // Taken over from the device list: start with what is already known.
    data["seeded_from_device_list"] = scanner::metersSeedFromDiscovery(argStr(args, "id"));
    return {};
  }
  if (!strcmp(cmd, "meters_remove")) {
    char key[9] = {0};
    const bool has_key = argStr(args, "id") && scanner::metersPointKey(argStr(args, "id"), key);
    const CmdError e = meterResult(scanner::metersRemove(argStr(args, "id")));
    if (e.code) return e;
    data["removed"] = argStr(args, "id");
    if (has_key) costs::forget(key);  // the tariff of its measuring point goes with it
    return {};
  }
  // Measuring point (D67): meter change, correction, reference readings.
  if (!strcmp(cmd, "meter_point")) {
    size_t n = 0;
    const int i = pointEntry(argStr(args, "id"), g_meter_snap, n);
    if (i < 0) return err("not_found", "meter not on whitelist");
    std::unique_ptr<scanner::PointDetail> pd(new (std::nothrow) scanner::PointDetail);  // only for this request
    if (!pd) return err("low_memory", "not enough free RAM");
    if (!scanner::metersPointDetail(g_meter_snap[i].cfg.id, *pd)) return err("not_found", "meter not on whitelist");
    fillPoint(data, g_meter_snap[i], *pd);
    return {};
  }
  if (!strcmp(cmd, "meter_change") || !strcmp(cmd, "meter_change_edit") || !strcmp(cmd, "meter_change_undo")) {
    const char* id = argStr(args, "id");
    char cur[9];
    if (!id || !scanner::metersPointKey(id, cur)) return err("not_found", "meter not on whitelist");
    uint32_t date = 0;
    int64_t old_end = 0, new_start = 0;
    const uint32_t today = localToday();
    if (strcmp(cmd, "meter_change_undo") != 0) {
      if (!argDate(args["date"], date)) return err("invalid_argument", "date: YYYY-MM-DD");
      if (today && date > today) return err("invalid_argument", "date: not in the future");
      if (!argMicro(args["old_end"], old_end))
        return err("invalid_argument", "old_end: end reading of the old meter, e.g. \"128.450\"");
      if (!argMicro(args["new_start"], new_start))
        return err("invalid_argument", "new_start: start reading of the new meter, e.g. \"0.000\"");
    }
    scanner::ChangeOut co;
    scanner::MeterResult r;
    const char* new_id = nullptr;
    if (!strcmp(cmd, "meter_change")) {
      size_t n = 0;
      const int i = pointEntry(id, g_meter_snap, n);
      if (i < 0) return err("not_found", "meter not on whitelist");
      new_id = argStr(args, "new_id");
      if (!new_id || !*new_id) new_id = g_meter_snap[i].cfg.id;  // correction of the same meter
      static char nid[9];
      strlcpy(nid, new_id, sizeof(nid));
      new_id = nid;
      r = scanner::metersChange(g_meter_snap[i].cfg.id, new_id, argStr(args, "manufacturer"), date, today, old_end,
                                new_start, co);
      if (r == scanner::MeterResult::Exists) return err("conflict", "new_id is already an own meter or the key of another measuring point");
    } else if (!strcmp(cmd, "meter_change_edit")) {
      r = scanner::metersChangeEdit(id, date, old_end, new_start, co);
      if (r == scanner::MeterResult::NotFound) return err("not_found", "no meter change recorded");
    } else {
      r = scanner::metersChangeUndo(id, co);
      if (r == scanner::MeterResult::NotFound) return err("not_found", "no meter change recorded");
      if (r == scanner::MeterResult::Exists) return err("conflict", "the old meter id is used by another own meter");
    }
    if (r == scanner::MeterResult::Invalid) return err("invalid_argument", "meter id (8 digits), manufacturer (3 letters) or reading out of range");
    if (const CmdError e = meterResult(r); e.code) return e;
    // a new meter: what the device list already knows of it
    if (new_id && strcmp(new_id, cur) != 0) data["seeded_from_device_list"] = scanner::metersSeedFromDiscovery(new_id);
    if (co.delta_u) {  // recorded day values follow the corrected offset
      uint32_t shifted = 0;
      const storage::Result sr = storage::shiftDays(co.point, co.from, co.delta_u, shifted);
      data["days_corrected"] = shifted;
      if (sr.code) data["warning"] = sr.message;
    }
    size_t n = 0;
    const int i = pointEntry(co.point, g_meter_snap, n);
    std::unique_ptr<scanner::PointDetail> pd(new (std::nothrow) scanner::PointDetail);
    if (pd && i >= 0 && scanner::metersPointDetail(g_meter_snap[i].cfg.id, *pd))
      fillPoint(data["point"].to<JsonObject>(), g_meter_snap[i], *pd);
    return {};
  }
  if (!strcmp(cmd, "meter_ref_add") || !strcmp(cmd, "meter_ref_remove")) {
    const char* id = argStr(args, "id");
    scanner::MeterResult r;
    if (!strcmp(cmd, "meter_ref_add")) {
      uint32_t date = 0;
      int64_t value = 0;
      if (!argDate(args["date"], date)) return err("invalid_argument", "date: YYYY-MM-DD");
      const uint32_t today = localToday();
      if (today && date > today) return err("invalid_argument", "date: not in the future");
      if (!argMicro(args["value"], value)) return err("invalid_argument", "value: reading on the display, e.g. \"0.077\"");
      r = scanner::metersRefAdd(id, date, argStr(args, "meter_id"), value);
      if (r == scanner::MeterResult::Invalid) return err("invalid_argument", "meter_id: a meter of this measuring point; value in range");
    } else {
      if (!args["index"].is<unsigned>()) return err("invalid_argument", "index: number of the reference reading");
      r = scanner::metersRefRemove(id, args["index"].as<unsigned>());
    }
    if (const CmdError e = meterResult(r); e.code) return e;
    size_t n = 0;
    const int i = pointEntry(id, g_meter_snap, n);
    std::unique_ptr<scanner::PointDetail> pd(new (std::nothrow) scanner::PointDetail);
    if (pd && i >= 0 && scanner::metersPointDetail(g_meter_snap[i].cfg.id, *pd))
      fillPoint(data["point"].to<JsonObject>(), g_meter_snap[i], *pd);
    return {};
  }
  // Tariffs and costs of own meters (D62, D64): the summary per meter comes
  // from costs::summarize (daily values + current reading).
  if (!strcmp(cmd, "costs") || !strcmp(cmd, "costs_set")) {
    const size_t n = scanner::metersSnapshot(g_meter_snap, scanner::metersCapacity());
    char ids[scanner::kMaxMeters][9], keys[scanner::kMaxMeters][9];
    double readings[scanner::kMaxMeters];
    for (size_t i = 0; i < n; ++i) {
      strlcpy(ids[i], g_meter_snap[i].cfg.id, sizeof(ids[i]));
      strlcpy(keys[i], g_meter_snap[i].point.id, sizeof(keys[i]));  // tariff of the measuring point (D67)
      const scanner::ValueSnapshot& v = g_meter_snap[i].stats.value;
      readings[i] = v.has_value ? static_cast<double>(v.mantissa) * pow(10.0, v.exp10) : NAN;
    }
    if (!strcmp(cmd, "costs_set")) {
      const char* mid = argStr(args, "id");
      if (mid && *mid) {
        char id[9];
        if (!scanner::normaliseMeterId(mid, id)) return err("invalid_argument", "meter id");
        int own = -1;
        for (size_t i = 0; i < n && own < 0; ++i)
          if (!strcmp(ids[i], id) || !strcmp(keys[i], id)) own = static_cast<int>(i);
        if (own < 0) return err("not_found", "not an own meter");
        const costs::Result r = costs::applyMeter(keys[own], args, data);
        if (r.code) return err(r.code, r.message);
        return {};
      }
      const costs::Result r = costs::applyGlobal(args);
      if (r.code) return err(r.code, r.message);
    }
    costs::fill(data, ids, keys, readings, n);
    return {};
  }
  if (!strcmp(cmd, "meters_rename")) {
    return meterResult(scanner::metersRename(argStr(args, "id"), argStr(args, "name")));
  }
  if (!strcmp(cmd, "telegrams")) {
    const uint32_t after = args["after_seq"] | 0u;
    uint32_t limit = args["limit"] | 4u;
    if (!g_tel_snap_cap) return err("low_memory", "page buffer not allocated");
    if (limit == 0 || limit > g_tel_snap_cap) limit = g_tel_snap_cap;
    // ?values=1 / true (query strings arrive as number or text)
    const JsonVariantConst vq = args["values"];
    const bool with_values = vq.is<bool>() ? vq.as<bool>()
                             : vq.is<int>() ? vq.as<int>() == 1
                             : (vq.is<const char*>() && !strcmp(vq.as<const char*>(), "true"));
    if (with_values) limit = 1;  // heap: the value list is large
    // ?records=0: list without the data record list (~1.5 KB less per
    // telegram; the web UI uses it, PLAN_HARDWARE 0.1). Default 1 (compatible).
    const JsonVariantConst rq = args["records"];
    bool with_records = !((rq.is<int>() && rq.as<int>() == 0) || (rq.is<bool>() && !rq.as<bool>()) ||
                          (rq.is<const char*>() && !strcmp(rq.as<const char*>(), "false")));
    // ?brief=1: header fields and raw HEX only, like the WebSocket event
    // (~1.0 KB instead of ~2.6 KB per telegram; measured 0.9.1).
    const JsonVariantConst bq = args["brief"];
    const bool brief = (bq.is<int>() && bq.as<int>() == 1) || (bq.is<bool>() && bq.as<bool>()) ||
                       (bq.is<const char*>() && !strcmp(bq.as<const char*>(), "true"));
    if (brief) with_records = false;
    int midx = -1;
    if (const char* mid = argStr(args, "meter_id")) {
      char id[9];
      if (!scanner::normaliseMeterId(mid, id)) return err("invalid_argument", "meter_id");
      const size_t n = scanner::metersSnapshot(g_meter_snap, scanner::metersCapacity());
      for (size_t i = 0; i < n; ++i)
        if (!strcmp(g_meter_snap[i].cfg.id, id)) midx = static_cast<int>(i);
      if (midx < 0) return err("not_found", "meter not on whitelist");
    }
    const size_t n = scanner::storeQuery(after, midx, g_tel_snap, limit);
    uint32_t oldest, newest;
    scanner::storeRange(oldest, newest);
    data["oldest_seq"] = oldest;
    data["newest_seq"] = newest;
    data["gap"] = (after != 0 && oldest > after + 1);  // records lost since after_seq
    JsonArray a = data["items"].to<JsonArray>();
    for (size_t i = 0; i < n; ++i) fillTelegram(a.add<JsonObject>(), g_tel_snap[i], with_values && !brief, with_records, !brief);
    return {};
  }
  if (!strcmp(cmd, "stream")) {
    g_stream = args["on"] | false;
    data["stream"] = g_stream;
    return {};
  }
  if (!strcmp(cmd, "ota_status")) {
    ota::fill(data);
    ota_online::fill(data["online"].to<JsonObject>());
    return {};
  }
  if (!strcmp(cmd, "ota_online_set") || !strcmp(cmd, "ota_check") || !strcmp(cmd, "ota_install")) {
    if (app.safe_mode) return err("unavailable", "safe mode: updates are disabled");
    ota_online::Result r = !strcmp(cmd, "ota_online_set") ? ota_online::applySettings(args)
                           : !strcmp(cmd, "ota_check")    ? ota_online::requestCheck()
                                                          : ota_online::requestInstall();
    if (r.code) return err(r.code, r.message);
    if (strcmp(cmd, "ota_online_set") != 0 && accepted) *accepted = true;
    ota_online::fill(data);
    return {};
  }
  if (!strcmp(cmd, "restart")) {
    data["restarting"] = true;
    scheduleRestart(500);  // after the response has been sent
    return {};
  }
  if (!strcmp(cmd, "help")) {
    JsonArray a = data["commands"].to<JsonArray>();
    for (const char* c : {"ping", "system", "status", "diagnostics", "stats", "scan_start", "scan_stop", "scan_status",
                          "radio", "radio_profiles", "radio_set", "radio_defaults", "radio_save", "radio_regs", "meters_list",
                          "meters_add", "meters_remove", "meters_rename", "telegrams", "telegram_get", "stream", "restart", "ota_status", "ota_online_set", "ota_check", "ota_install",
                          "health", "capabilities", "selftest", "logs", "network", "network_set", "network_confirm",
                          "network_rollback", "network_reset", "network_scan", "network_roaming_set", "network_roaming_check", "job", "storage", "auth_show",
                          "auth_rotate_token", "auth_rotate_ap_password", "access", "access_set", "devices",
                          "devices_clear", "discovery_set", "mqtt", "mqtt_set", "mqtt_test", "modbus", "modbus_set", "display", "display_set",
                          "display_action", "display_scan", "led", "led_set", "led_action", "power", "hardware",
                          "hardware_set", "hardware_test", "hardware_discard", "hardware_reset", "hardware_sd_set",
                          "storage_set", "storage_action",
                          "storage_format", "storage_files", "history", "costs", "costs_set", "mail", "mail_set", "mail_test", "mail_send",
                          "meter_key_set", "meter_key_clear", "meter_point", "meter_change", "meter_change_edit",
                          "meter_change_undo", "meter_ref_add", "meter_ref_remove", "catalog", "catalog_manufacturers", "catalog_families",
                          "catalog_lookup", "help"})
      a.add(c);
    return {};
  }
  return err("unknown_command", cmd);
}

void commandsBegin() {
  const auto& rp = core::resources();
  if (!g_meter_snap) g_meter_snap = scanner::metersSnapshotBuffer();
  if (!g_tel_snap) {
    if (void* p = core::planAlloc(rp.telegrams_per_page * sizeof(scanner::TelegramRecord))) {
      g_tel_snap = static_cast<scanner::TelegramRecord*>(p);
      g_tel_snap_cap = rp.telegrams_per_page;
    }
  }
  if (!g_dev_snap) {
    if (void* p = core::planAlloc(rp.devices_per_page * sizeof(scanner::DeviceEntry))) {
      g_dev_snap = static_cast<scanner::DeviceEntry*>(p);
      g_dev_snap_cap = rp.devices_per_page;
    }
  }
}

}  // namespace api
