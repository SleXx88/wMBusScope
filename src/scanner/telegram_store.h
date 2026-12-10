#pragma once
// Bounded RAM ring buffer of the user's own telegrams (whitelisted only).
// Sequence numbers are monotonic per boot; readers query with after_seq.

#include <stdint.h>

#include "rx_types.h"
#include "wmbus_frame.h"
#include "wmbus_header.h"

namespace scanner {

// Capacity from the memory plan (core/resource_plan): 24 without PSRAM (~9 KB,
// 0.9.0: was 32, heap headroom for the web server, docs/dev/DECISIONS.md D23).

enum class DecodeStatus : uint8_t {
  NotAttempted, KeyRequired, Unencrypted, UnknownFormat, Decoded,
  DecryptionFailed,   // key stored, but the decrypted data failed the check (wrong key?)
  MethodUnsupported,  // encrypted with a method wMBusScope does not implement (mode 7, ELL CTR, ...)
};
const char* toString(DecodeStatus d);

struct TelegramRecord {
  uint32_t seq;
  uint32_t uptime_ms;
  int16_t rssi_dbm_x2;
  RxMode mode;
  wmbus::FrameFormat format;
  wmbus::CrcStatus crc;
  uint8_t meter_index;
  DecodeStatus decode;
  uint8_t security;   // wmbus::Security
  uint8_t driver;     // wmbus::Driver
  wmbus::Header hdr;
  uint16_t raw_len;                      // link layer bytes incl. CRCs, starting with L
  uint8_t raw[wmbus::kMaxRawFrame];
};

void storeBegin();
size_t storeCapacity();
uint32_t storePush(TelegramRecord& rec);  // assigns seq, returns it
// Copies up to `cap` records with seq > after_seq (optionally only meter_idx
// >= 0) into out, oldest first. Returns count.
size_t storeQuery(uint32_t after_seq, int meter_idx, TelegramRecord* out, size_t cap);
bool storeGet(uint32_t seq, TelegramRecord& out);
void storeRange(uint32_t& oldest, uint32_t& newest);

}  // namespace scanner
