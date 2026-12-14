#pragma once
// Stored form of the whitelist (D72). Up to 1.1.0 NVS held one fixed block of
// eight entries. Boards with PSRAM take more meters: entries 9 and up are kept
// in a second block of the same layout next to it. The first block never
// changes its format, so an update has nothing to convert and an older
// firmware still finds the first eight meters.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace scanner {

constexpr size_t kMetersPerBlock = 8;  // layout of the NVS blobs, never change
constexpr uint8_t kMeterBlockVersion = 1;

struct MeterConfig {
  char id[9];            // 8 hex/BCD digits, upper case, leading zeros kept
  char manufacturer[4];  // optional 3-letter code, "" = any
  char name[25];
};

struct MeterBlock {
  uint8_t version;
  uint8_t count;
  MeterConfig cfg[kMetersPerBlock];
};
static_assert(sizeof(MeterConfig) == 38, "stored layout");
static_assert(sizeof(MeterBlock) == 306, "stored layout");

// Entries of block `k` (0 or 1) out of `n` meters; at(i) returns the i-th one.
template <typename At>
MeterBlock packMeterBlock(size_t k, size_t n, At at) {
  MeterBlock b{};
  b.version = kMeterBlockVersion;
  for (size_t i = k * kMetersPerBlock; i < n && b.count < kMetersPerBlock; ++i) b.cfg[b.count++] = at(i);
  return b;
}

inline bool validMeterBlock(const MeterBlock& b, size_t stored_bytes) {
  return stored_bytes == sizeof(MeterBlock) && b.version == kMeterBlockVersion && b.count <= kMetersPerBlock;
}

// Appends the entries of a block to out[0..n). An id that is already there is
// skipped: after a power loss between the two writes of a removal the first
// entry of the second block can be stored twice. Returns the new count.
inline size_t appendMeterBlock(const MeterBlock& b, MeterConfig* out, size_t n, size_t cap) {
  for (size_t i = 0; i < b.count && i < kMetersPerBlock; ++i) {
    MeterConfig c = b.cfg[i];
    c.id[sizeof(c.id) - 1] = 0;
    c.manufacturer[sizeof(c.manufacturer) - 1] = 0;
    c.name[sizeof(c.name) - 1] = 0;
    bool known = false;
    for (size_t k = 0; k < n && !known; ++k) known = !strcmp(out[k].id, c.id);
    if (known) continue;
    if (n >= cap) break;
    out[n++] = c;
  }
  return n;
}

}  // namespace scanner
