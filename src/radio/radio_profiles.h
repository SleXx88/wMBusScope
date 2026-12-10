#pragma once
// Validated receive profiles. Values are taken from established SX1276
// wM-Bus receivers (see docs/dev/WMBUS.md for sources); nothing here is guessed.

#include <stddef.h>
#include <stdint.h>

namespace radio {

struct ProfileParams {
  const char* id;            // stable id used by API/CLI
  const char* description;
  const char* modes;         // modes received simultaneously
  uint32_t frequency_hz;
  uint32_t bitrate_bps;      // chip rate
  uint32_t fdev_hz;
  uint8_t reg_rxbw;          // SX1276 RegRxBw encoding
  uint8_t reg_afcbw;         // SX1276 RegAfcBw encoding
  uint8_t sx126x_bw;         // SX126x GFSK RX bandwidth code (double sideband), 0 = not validated for SX126x
  uint8_t cc1101_bw;         // CC1101 MDMCFG4[7:4] channel filter (double sideband), 0 = not validated for CC1101
  uint8_t sync_len;
  uint8_t sync[3];
  bool implemented;          // false -> visible but disabled
  const char* source;
};

// Profile table (first entry is the protected default).
extern const ProfileParams kProfiles[];
extern const size_t kProfileCount;

const ProfileParams* findProfile(const char* id);
const ProfileParams& defaultProfile();

// Single side bandwidth in Hz for a RegRxBw/RegAfcBw value (0 if invalid).
uint32_t rxBwHz(uint8_t reg);

}  // namespace radio
