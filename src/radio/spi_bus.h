#pragma once
// SPI controller used for the radio. The classic ESP32 names it VSPI, the
// ESP32-S3 has no VSPI (FSPI is the general purpose controller there).
#include <SPI.h>

namespace radio {
#if CONFIG_IDF_TARGET_ESP32
constexpr uint8_t kRadioSpiHost = VSPI;
#else
constexpr uint8_t kRadioSpiHost = FSPI;
#endif
}  // namespace radio
