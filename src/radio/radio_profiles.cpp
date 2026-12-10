#include "radio_profiles.h"

#include <string.h>

namespace radio {

const ProfileParams kProfiles[] = {
    // SX126x filter 187.2 kHz (0x12) since 0.9.11: side-by-side test 2026-12-04 (TEST_REPORT) gave +4-5 % valid
    // frames on the Heltec V4.3 against 234 kHz, 0..+3 % on the V4.2; wider filters lost 6-8 %.
    // CC1101 filter: 232 kHz (0x07) is the measured default of Kustonium@e5d4d84, 325 kHz (0x05) the value of TI AN067.
    {"C1T1", "C1 (Frame A/B) und T1 gleichzeitig, 868,95 MHz", "C1,T1", 868950000, 100000, 50000, 0x02, 0x02, 0x12, 0x07, 2,
     {0x54, 0x3D, 0x00}, true,
     "Kustonium/esphome-wmbus-bridge-rawonly@1e3aacd transceiver_sx1276 (mode both)"},
    {"C1T1_WIDE", "C1/T1 mit breiterem RX-Filter (200/333 kHz)", "C1,T1", 868950000, 100000, 50000, 0x09, 0x10, 0x11, 0x05,
     2, {0x54, 0x3D, 0x00}, true, "SzczepanLeon/esphome-components@76dda80 transceiver_sx1276"},
#ifdef MS_TEST_BW_PROFILES
    // A/B test only (build flag): C1T1 with other SX126x filter widths or
    // centre frequencies;
    // SX1276 values identical to C1T1. docs/dev/ISSUE_HELTEC_EMPFANG.md
    {"C1T1_BW312", "Test: C1/T1, SX126x-Filter 312 kHz", "C1,T1", 868950000, 100000, 50000, 0x02, 0x02, 0x19, 0x07, 2,
     {0x54, 0x3D, 0x00}, true, "test variant of C1T1 (RadioLib RADIOLIB_SX126X_GFSK_RX_BW_312_0)"},
    {"C1T1_BW234", "Test: C1/T1, SX126x-Filter 234 kHz (bis 0.9.10)", "C1,T1", 868950000, 100000, 50000, 0x02, 0x02,
     0x0A, 0x07, 2, {0x54, 0x3D, 0x00}, true, "test variant of C1T1 (RadioLib RADIOLIB_SX126X_GFSK_RX_BW_234_3)"},
    {"C1T1_BW156", "Test: C1/T1, SX126x-Filter 156 kHz", "C1,T1", 868950000, 100000, 50000, 0x02, 0x02, 0x1A, 0x07, 2,
     {0x54, 0x3D, 0x00}, true, "test variant of C1T1 (RadioLib RADIOLIB_SX126X_GFSK_RX_BW_156_2)"},
    {"C1T1_FM20", "Test: C1/T1, Mittenfrequenz -20 kHz", "C1,T1", 868930000, 100000, 50000, 0x02, 0x02, 0x12, 0x07, 2,
     {0x54, 0x3D, 0x00}, true, "test variant of C1T1, frequency offset -20 kHz"},
    {"C1T1_FP20", "Test: C1/T1, Mittenfrequenz +20 kHz", "C1,T1", 868970000, 100000, 50000, 0x02, 0x02, 0x12, 0x07, 2,
     {0x54, 0x3D, 0x00}, true, "test variant of C1T1, frequency offset +20 kHz"},
#endif
#ifdef MS_TEST_AFC_HOLD
    // A/B test only (build flag): SX1276 without clearing the AFC, as up to 1.0.0-beta.5. TEST_REPORT 2026-12-08
    {"C1T1_AFCHOLD", "Test: C1T1, AFC nicht löschen", "C1,T1", 868950000, 100000, 50000, 0x02, 0x02, 0x12, 0x07, 2,
     {0x54, 0x3D, 0x00}, true, "test variant of C1T1"},
    {"C1T1_WIDE_AFCHOLD", "Test: C1T1_WIDE, AFC nicht löschen", "C1,T1", 868950000, 100000, 50000, 0x09, 0x10, 0x11,
     0x05, 2, {0x54, 0x3D, 0x00}, true, "test variant of C1T1_WIDE"},
#endif
    {"S1", "S1, 868,30 MHz, 32,768 kcps Manchester", "S1", 868300000, 32768, 50000, 0x02, 0x02, 0x00, 0x00, 3,
     {0x54, 0x76, 0x96}, false,
     "Kustonium/esphome-wmbus-bridge-rawonly@1e3aacd (experimental); Manchester decoder not implemented yet"},
};
const size_t kProfileCount = sizeof(kProfiles) / sizeof(kProfiles[0]);

const ProfileParams* findProfile(const char* id) {
  if (id == nullptr) return nullptr;
  for (size_t i = 0; i < kProfileCount; ++i)
    if (strcasecmp(kProfiles[i].id, id) == 0) return &kProfiles[i];
  return nullptr;
}

const ProfileParams& defaultProfile() { return kProfiles[0]; }

uint32_t rxBwHz(uint8_t reg) {
  const uint8_t mant_code = (reg >> 3) & 0x03;
  const uint8_t exp = reg & 0x07;
  if (mant_code > 2 || exp == 0) return 0;
  const uint32_t mant = 16 + 4 * mant_code;
  return 32000000UL / (mant * (1UL << (exp + 2)));
}

}  // namespace radio
