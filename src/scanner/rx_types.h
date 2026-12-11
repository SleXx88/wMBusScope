#pragma once
// Data passed from the radio task to the processor task, and global counters.

#include <atomic>
#include <stdint.h>

#include "wmbus_frame.h"
#include "wmbus_records.h"

namespace scanner {

enum class RxMode : uint8_t { Unknown = 0, C1 = 1, T1 = 2, S1 = 3 };
const char* toString(RxMode m);

// Maximum on-air bytes after the sync word: T1 Frame A with L=255 encoded
// 3-of-6 = 435 bytes; C1 = 2 frame-type bytes + 290.
constexpr size_t kMaxAirBytes = 440;

struct RxFrame {
  int64_t sync_us;          // ISR timestamp (esp_timer) of first FifoLevel IRQ
  uint32_t uptime_ms;
  int16_t rssi_dbm_x2;      // latched while the frame was on air
  RxMode mode;
  wmbus::FrameFormat format;
  bool has_freq_offset;
  int32_t freq_offset_hz;   // carrier offset of this frame (SX1276, CC1101)
  bool prefix_fixed;        // C frame-type byte accepted with one bit error (see radio_task.cpp)
  uint16_t len;             // bytes in air[]
  uint8_t air[kMaxAirBytes];
};

// Event counters. Written by radio/processor tasks, read by anyone.
// Relaxed atomics: each counter is independent.
struct Counters {
  std::atomic<uint32_t> irq{0};               // DIO1 FifoLevel interrupts
  std::atomic<uint32_t> rx_attempts{0};       // sync detected / frame read started
  std::atomic<uint32_t> frames_complete{0};   // full length read
  std::atomic<uint32_t> header_invalid{0};    // first bytes not C/T, bad L, 3-of-6 error
  std::atomic<uint32_t> fifo_overruns{0};
  std::atomic<uint32_t> fifo_overrun_last_ms{0};  // uptime of the last overrun + 1, 0 = none yet
  std::atomic<uint32_t> rx_timeouts{0};
  std::atomic<uint32_t> queue_drops{0};       // radio -> processor queue full
  std::atomic<uint32_t> queue_max_depth{0};
  std::atomic<uint32_t> preamble_restarts{0}; // preamble w/o sync -> demod restart
  std::atomic<uint32_t> reinits{0};
  std::atomic<uint32_t> radio_errors{0};      // RX could not be re-armed (after retry)
  std::atomic<uint32_t> arm_retries{0};       // first RX arm attempt failed
  std::atomic<uint32_t> latency_max_us{0};    // IRQ -> radio task service
  std::atomic<uint32_t> frame_read_max_us{0}; // first service -> frame complete
  std::atomic<uint32_t> rx_gap_max_us{0};     // frame complete -> RX re-armed
  std::atomic<uint32_t> arm_fsrx_max_us{0};   // RX command -> PLL lock
  // processor results
  std::atomic<uint32_t> crc_ok{0};
  std::atomic<uint32_t> crc_fail{0};
  std::atomic<uint32_t> decode_errors{0};     // 3-of-6 / structure errors after read
  std::atomic<uint32_t> mode_c1{0};
  std::atomic<uint32_t> mode_t1{0};
  std::atomic<uint32_t> frame_a{0};
  std::atomic<uint32_t> frame_b{0};
  std::atomic<uint32_t> foreign_frames{0};    // CRC-valid header, not on whitelist
  std::atomic<uint32_t> foreign_qds{0};       // subset with manufacturer QDS (aggregate only)
  std::atomic<uint32_t> own_frames{0};
  std::atomic<uint32_t> own_crc_fail{0};      // own ID (block 1 CRC ok) but later block bad
  std::atomic<uint32_t> ring_overwrites{0};
  std::atomic<uint32_t> values_decoded{0};    // telegrams with a decoded primary value
  std::atomic<uint32_t> value_flash_writes{0}; // persisted own-meter readings (NVS)
  std::atomic<uint32_t> value_flash_write_max_us{0};
  // header_invalid split by cause (aggregate only, no frame bytes kept).
  // C: 0x54 after the sync word, then 0xCD/0x3D expected. T: 3-of-6 symbols.
  std::atomic<uint32_t> hi_c_prefix_near{0};  // 2nd byte 1 bit from 0xCD/0x3D (only with MS_STRICT_C_PREFIX)
  std::atomic<uint32_t> hi_c_prefix_far{0};   // 2nd byte further off
  std::atomic<uint32_t> hi_c_length{0};       // C prefix ok, L field invalid
  std::atomic<uint32_t> hi_t_sym1{0};         // exactly 1 of 4 symbols invalid
  std::atomic<uint32_t> hi_t_sym2plus{0};     // 2..4 of 4 symbols invalid (noise-like)
  std::atomic<uint32_t> hi_t_length{0};       // symbols ok, L field invalid / too long
  std::atomic<uint32_t> c_prefix_fixed{0};        // C frames read with a 1-bit-corrected frame-type byte
  std::atomic<uint32_t> c_prefix_fixed_crc_ok{0}; // ... of which all CRC blocks were valid
  // RSSI at sync in 10 dB steps: [0] < -110 dBm, [i] = -120+10i .. -110+10i, [9] >= -30 dBm.
  static constexpr size_t kRssiBins = 10;
  std::atomic<uint32_t> rssi_header_invalid[kRssiBins]{};
  std::atomic<uint32_t> rssi_complete[kRssiBins]{};
  // Carrier offset (AFC) in 10 kHz steps: [0] < -60 kHz, [i] = -70+10i .. -60+10i kHz, [13] >= 60 kHz.
  static constexpr size_t kOffsetBins = 14;
  std::atomic<uint32_t> offset_crc_ok[kOffsetBins]{};
  std::atomic<uint32_t> offset_crc_fail[kOffsetBins]{};
  std::atomic<uint32_t> offset_own[kOffsetBins]{};      // own meters, CRC valid (subset of offset_crc_ok)
  std::atomic<uint32_t> offset_no_sync[kOffsetBins]{};  // preamble without sync word (mostly noise)
};

inline size_t offsetBin(int32_t hz) {
  if (hz < -60000) return 0;
  const size_t i = static_cast<size_t>((hz + 70000) / 10000);
  return i >= Counters::kOffsetBins ? Counters::kOffsetBins - 1 : i;
}

Counters& counters();

// Compact copy of a decoded primary reading (value + meter clock).
struct ValueSnapshot {
  int64_t mantissa = 0;
  int64_t utc_ms = 0;             // reception time (UTC ms) if NTP was synced, else 0
  char unit[8] = {0};
  int8_t exp10 = 0;
  uint8_t quantity = 0;           // wmbus::Quantity
  uint8_t status = 0xFF;          // wmbus::DecodeResult, 0xFF = not decoded (CRC invalid)
  bool has_value = false;
  bool has_dt = false;
  bool dt_has_time = false;
  uint8_t dt_month = 0, dt_day = 0, dt_hour = 0, dt_min = 0;
  uint16_t dt_year = 0;
  uint32_t at_ms = 0;             // uptime of the telegram that carried it (0 if restored)
  bool restored = false;          // loaded from flash after a restart
  bool from_walk_by = false;      // taken from the QUNDIS walk-by block (CI 0x78)
};

// Additional values of an own meter (see wmbus::Extra), merged slot by slot
// over telegrams: a slot keeps its last value until a telegram carries it
// again (QUNDIS alternates telegram types with different content). RAM only.
struct ExtraSnap {
  int32_t mantissa = 0;
  const char* unit = "";  // static string from the decoder
  uint32_t at_ms = 0;     // uptime of the telegram that carried it
  uint16_t year = 0;
  uint8_t month = 0, day = 0;
  int8_t exp10 = 0;
  uint8_t storage = 0;
  bool present = false, is_date = false, date_valid = false;
};
struct ExtrasSnapshot {
  ExtraSnap v[wmbus::kExtraCount];
  bool has_status = false;  // TPL status byte seen
  uint8_t status = 0;
  uint32_t status_at_ms = 0;
  // Manufacturer status flags (wmbus_flags) and battery warning bits.
  bool has_flags = false;
  int16_t flags_rule = -1;
  uint32_t flags = 0;
  uint32_t flags_at_ms = 0;
  bool battery_known = false;  // a telegram carried a readable battery warning bit
  bool battery_low = false;    // ... set in the newest such telegram
};
// Battery warning from any source: TPL "power low" or a manufacturer flag.
inline bool batteryWarning(const ExtrasSnapshot& x) {
  return (x.has_status && (x.status & 0x04)) || (x.battery_known && x.battery_low);
}
void toSnapshot(const wmbus::Reading& r, uint32_t at_ms, ValueSnapshot& out);
const char* valueStatusString(const ValueSnapshot& v);

inline void atomicMax(std::atomic<uint32_t>& a, uint32_t v) {
  uint32_t cur = a.load(std::memory_order_relaxed);
  while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
  }
}

}  // namespace scanner
