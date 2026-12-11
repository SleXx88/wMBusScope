#include "processor.h"

#include <string.h>

#include "discovery.h"
#include "meters.h"
#include "network/net_manager.h"
#include "radio_task.h"
#ifdef MS_TEST_CC1101
#include "radio/cc1101.h"
#endif
#include "rx_types.h"
#include "telegram_store.h"
#include "wmbus_crypto.h"
#include "wmbus_frame.h"
#include "wmbus_header.h"
#include "wmbus_records.h"

namespace scanner {

namespace {

constexpr UBaseType_t kQueueDepth = 6;
TaskHandle_t g_task = nullptr;
QueueHandle_t g_in_q = nullptr;

// Static work buffers (processor task only).
RxFrame g_in;
uint8_t g_link[wmbus::kMaxRawFrame];  // link layer frame incl. CRC, starts with L
uint8_t g_data[wmbus::kMaxData];      // CRC stripped
TelegramRecord g_rec;
wmbus::Reading g_rd;  // last decode (processor task only; kept off the stack)

}  // namespace

void toSnapshot(const wmbus::Reading& r, uint32_t at_ms, ValueSnapshot& v) {
  v = ValueSnapshot{};
  v.status = static_cast<uint8_t>(r.result);
  v.at_ms = at_ms;
  if (r.has_value) {
    v.has_value = true;
    v.mantissa = r.value.mantissa;
    v.exp10 = r.value.exp10;
    strlcpy(v.unit, r.value.unit, sizeof(v.unit));
    v.quantity = static_cast<uint8_t>(r.value.quantity);
    v.from_walk_by = r.value_from_walk_by;
  }
  if (r.has_datetime) {
    v.has_dt = true;
    v.dt_has_time = r.datetime.quantity == wmbus::Quantity::DateTime;
    v.dt_year = r.datetime.year;
    v.dt_month = r.datetime.month;
    v.dt_day = r.datetime.day;
    v.dt_hour = r.datetime.hour;
    v.dt_min = r.datetime.minute;
  }
}

const char* valueStatusString(const ValueSnapshot& v) {
  if (v.status == 0xFF) return "not_decoded";
  if (v.has_value) return "decoded";
  const auto r = static_cast<wmbus::DecodeResult>(v.status);
  if (r == wmbus::DecodeResult::Ok) return "no_value";
  return wmbus::toString(r);
}

namespace {

// Status of an own telegram whose primary value was not decoded. A failed
// decoding is never reported as "encrypted" unless the header says so.
DecodeStatus decodeStatusFor(wmbus::Security sec, const wmbus::Reading& rd) {
  switch (sec) {
    case wmbus::Security::Encrypted: return DecodeStatus::KeyRequired;
    case wmbus::Security::DecryptFailed: return DecodeStatus::DecryptionFailed;
    case wmbus::Security::Unsupported: return DecodeStatus::MethodUnsupported;
    default: break;
  }
  if (rd.result == wmbus::DecodeResult::UnsupportedFormat || rd.result == wmbus::DecodeResult::Scrambled)
    return DecodeStatus::UnknownFormat;
  if (rd.result == wmbus::DecodeResult::Encrypted) return DecodeStatus::KeyRequired;
  return DecodeStatus::Unencrypted;  // readable, but no primary value in this telegram
}

#ifdef MS_TEST_CC1101
void testErrors(const RxFrame& f) {
  radio::Cc1101Test& t = radio::g_cc1101_test;
  auto& e = t.fr[t.frames % t.kEvents];
  e = {f.uptime_ms, 0, f.rssi_dbm_x2, static_cast<int16_t>(f.freq_offset_hz / 1000), f.len,
       static_cast<uint8_t>(f.mode), 0};
  if (f.mode == RxMode::T1) {
    for (size_t at = 0; at < f.len && e.blocks < 32; at += 18, ++e.blocks) {
      const size_t n = f.len - at < 18 ? f.len - at : 18;
      if (wmbus::invalid3of6Symbols(f.air + at, n, n * 8 / 6)) e.bad |= 1UL << e.blocks;
    }
  } else if (f.format == wmbus::FrameFormat::A) {
    for (size_t at = 2; at + 2 < f.len && e.blocks < 32; ++e.blocks) {
      const size_t max = e.blocks ? 16 : 10, left = f.len - at - 2, n = left < max ? left : max;
      const uint16_t crc = wmbus::crc16(f.air + at, n);
      if (f.air[at + n] != (crc >> 8) || f.air[at + n + 1] != (crc & 0xFF)) e.bad |= 1UL << e.blocks;
      at += n + 2;
    }
  }
  ++t.frames;
}
#endif

void process(const RxFrame& f) {
#ifdef MS_TEST_CC1101
  testErrors(f);
#endif
  Counters& c = counters();
  size_t link_len = 0;
  wmbus::FrameFormat fmt = f.format;

  if (f.mode == RxMode::C1) {
    if (f.len < 3) { c.decode_errors++; return; }
    link_len = f.len - 2;
    if (link_len > sizeof(g_link)) { c.decode_errors++; return; }
    memcpy(g_link, f.air + 2, link_len);
    c.mode_c1++;
  } else if (f.mode == RxMode::T1) {
    uint8_t first[2];
    if (!wmbus::decode3of6(f.air, f.len, first, 2)) { c.decode_errors++; return; }
    link_len = wmbus::rawLengthFrameA(first[0]);
    if (link_len == 0 || link_len > sizeof(g_link) ||
        !wmbus::decode3of6(f.air, f.len, g_link, link_len)) {
      c.decode_errors++;
      return;
    }
    c.mode_t1++;
  } else {
    c.decode_errors++;
    return;
  }

  wmbus::StripResult sr;
  const bool ok = (fmt == wmbus::FrameFormat::B) ? wmbus::stripFrameB(g_link, link_len, g_data, sizeof(g_data), sr)
                                                 : wmbus::stripFrameA(g_link, link_len, g_data, sizeof(g_data), sr);
  if (!ok) { c.decode_errors++; return; }
  if (fmt == wmbus::FrameFormat::B) c.frame_b++; else c.frame_a++;
  if (sr.crc == wmbus::CrcStatus::Valid) c.crc_ok++; else c.crc_fail++;
  if (f.has_freq_offset) {
    const bool valid = sr.crc == wmbus::CrcStatus::Valid;
    (valid ? c.offset_crc_ok : c.offset_crc_fail)[offsetBin(f.freq_offset_hz)]++;
    if (valid) noteValidOffset(f.freq_offset_hz);
  }
  if (f.prefix_fixed && sr.crc == wmbus::CrcStatus::Valid) c.c_prefix_fixed_crc_ok++;

  // The address is only trustworthy if the CRC block that contains it is ok.
  if (!sr.first_block_ok) return;

  wmbus::Header h;
  if (!wmbus::parseHeader(g_data, sr.data_len, h)) return;
  const int idx = metersMatch(h);
  if (idx < 0 && !discoveryRecording()) {
    // D69: outside a device search other devices are only counted, their
    // telegrams are neither decoded nor listed.
    if (sr.crc == wmbus::CrcStatus::Valid) {
      c.foreign_frames++;
      if (h.m_field == 0x4493) c.foreign_qds++;
    }
    return;
  }
  // Decode the application layer of unencrypted telegrams (user decision
  // D12: values for all devices in range; RAM only, see docs/dev/DECISIONS.md).
  // Own meters with a stored key are decrypted first (in place, g_data).
  // Foreign telegrams are never decrypted.
  ValueSnapshot val;
  const bool crc_valid = sr.crc == wmbus::CrcStatus::Valid;
  wmbus::Security sec = wmbus::Security::Unknown;
  g_rd = wmbus::Reading{};
  if (crc_valid) {
    uint8_t key[16];
    const bool has_key = idx >= 0 && metersKeyByIndex(idx, key);
    sec = wmbus::decryptTelegram(g_data, sr.data_len, h, has_key ? key : nullptr);
    if (has_key) wmbus::secureZero(key, sizeof(key));
    // Diehl IZAR PRIOS: descrambled for own meters only, never for other
    // devices in range (D61).
    if (idx >= 0 && h.diehl_prios && wmbus::descramblePrios(g_data, sr.data_len, h)) sec = wmbus::Security::Descrambled;
    g_rd = wmbus::decodeReading(g_data, sr.data_len, h);
    // A proprietary layout that a driver decoded completely is plain text.
    if (sec == wmbus::Security::Unknown && h.tpl == wmbus::TplType::Mfct && g_rd.result == wmbus::DecodeResult::Ok)
      sec = wmbus::Security::None;
    toSnapshot(g_rd, f.uptime_ms, val);
    const int64_t utc = net::utcMsForUptime(f.uptime_ms);
    val.utc_ms = utc > 0 ? utc : 0;
    if (g_rd.has_value) c.values_decoded++;
  }
  discoveryRecord(h, f.uptime_ms, f.rssi_dbm_x2, static_cast<uint8_t>(f.mode), static_cast<uint8_t>(fmt), crc_valid,
                  crc_valid ? &val : nullptr, static_cast<uint8_t>(sec), static_cast<uint8_t>(g_rd.driver));
  if (idx < 0) {
    // Not an own meter: only the discovery table (RAM, metadata) and counters;
    // no telegram storage, no raw data.
    if (sr.crc == wmbus::CrcStatus::Valid) {
      c.foreign_frames++;
      if (h.m_field == 0x4493) c.foreign_qds++;
    }
    return;
  }

  const bool crc_ok = sr.crc == wmbus::CrcStatus::Valid;
  c.own_frames++;
  if (!crc_ok) c.own_crc_fail++;
  else if (f.has_freq_offset) c.offset_own[offsetBin(f.freq_offset_hz)]++;
  metersRecord(idx, h, f.uptime_ms, f.rssi_dbm_x2, static_cast<uint8_t>(f.mode), crc_ok, crc_ok ? &val : nullptr,
               crc_ok ? &g_rd.extras : nullptr, static_cast<uint8_t>(sec), static_cast<uint8_t>(g_rd.driver));

  g_rec.uptime_ms = f.uptime_ms;
  g_rec.rssi_dbm_x2 = f.rssi_dbm_x2;
  g_rec.mode = f.mode;
  g_rec.format = fmt;
  g_rec.crc = sr.crc;
  g_rec.meter_index = static_cast<uint8_t>(idx);
  g_rec.hdr = h;
  g_rec.hdr.decrypted = false;  // the ring keeps the raw (encrypted) frame
  g_rec.hdr.prios_plain = false;
  g_rec.security = static_cast<uint8_t>(sec);
  g_rec.driver = static_cast<uint8_t>(g_rd.driver);
  g_rec.decode = crc_ok ? decodeStatusFor(sec, g_rd) : DecodeStatus::NotAttempted;
  if (crc_ok && val.has_value) g_rec.decode = DecodeStatus::Decoded;
  g_rec.raw_len = static_cast<uint16_t>(link_len);
  memcpy(g_rec.raw, g_link, link_len);
  storePush(g_rec);
}

void processorTask(void*) {
  for (;;) {
    if (xQueueReceive(g_in_q, &g_in, pdMS_TO_TICKS(60000)) == pdTRUE) {
      process(g_in);
    }
    // Persist changed own-meter readings, rate limited (flash writes stall
    // both cores briefly; see docs/dev/DECISIONS.md D13).
    metersPersistIfDue(false);
  }
}

}  // namespace

bool restoreTelegram(const TelegramRecord& r, uint8_t* data, size_t cap, size_t& len, wmbus::Header& h,
                     wmbus::Security& sec) {
  wmbus::StripResult sr;
  const bool ok = r.format == wmbus::FrameFormat::B ? wmbus::stripFrameB(r.raw, r.raw_len, data, cap, sr)
                                                    : wmbus::stripFrameA(r.raw, r.raw_len, data, cap, sr);
  sec = wmbus::Security::Unknown;
  if (!ok || sr.crc != wmbus::CrcStatus::Valid || !wmbus::parseHeader(data, sr.data_len, h)) return false;
  len = sr.data_len;
  uint8_t key[16];
  const bool has_key = metersKeyById(h.id, key);
  sec = wmbus::decryptTelegram(data, len, h, has_key ? key : nullptr);
  if (has_key) wmbus::secureZero(key, sizeof(key));
  // The ring holds own meters only (D61: PRIOS is read for them).
  if (h.diehl_prios && wmbus::descramblePrios(data, len, h)) sec = wmbus::Security::Descrambled;
  if (sec == wmbus::Security::Unknown && h.tpl == wmbus::TplType::Mfct &&
      wmbus::decodeReading(data, len, h).result == wmbus::DecodeResult::Ok)
    sec = wmbus::Security::None;
  return true;
}

QueueHandle_t createRxQueue() { return xQueueCreate(kQueueDepth, sizeof(RxFrame)); }

bool startProcessorTask(QueueHandle_t in) {
  if (in == nullptr) return false;
  g_in_q = in;
  return xTaskCreatePinnedToCore(processorTask, "wmbus_proc", 5120, nullptr, 10, &g_task, 1) == pdPASS;
}

uint32_t processorTaskStackFree() { return g_task ? uxTaskGetStackHighWaterMark(g_task) : 0; }

}  // namespace scanner
