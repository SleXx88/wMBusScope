#include "driver.h"

#include <Arduino.h>
#include <string.h>

#include "board_profile.h"
#ifdef MS_BOARD_CUSTOM
#include "cc1101.h"
#endif
#if defined(MS_RADIO_SX1262) || defined(MS_BOARD_CUSTOM)
#include "sx1262.h"
#endif
#if !defined(MS_RADIO_SX1262) || defined(MS_BOARD_CUSTOM)
#include "sx1276.h"
#endif

namespace radio {

bool lineIs(int8_t pin, bool high) {
  pinMode(pin, high ? INPUT_PULLDOWN : INPUT_PULLUP);
  delayMicroseconds(100);
  const bool ok = (digitalRead(pin) == HIGH) == high;
  pinMode(pin, INPUT);
  return ok;
}

// Fixed boards: one driver, chosen by the build environment (MS_RADIO_*).
// Self-built hardware: chosen by the chip in the settings. Without settings the
// SX1276 driver only answers capability questions; it never touches a pin
// because nothing calls probe().
Driver& boardDriver() {
#if defined(MS_BOARD_CUSTOM)
  if (!strcmp(board::profile().radio_family, "SX1262")) {
    static Sx1262 sx1262(board::profile());
    return sx1262;
  }
  if (!strcmp(board::profile().radio_family, "CC1101")) {
    static Cc1101 drv_cc1101(board::profile());
    return drv_cc1101;
  }
  static Sx1276 sx1276(board::profile());
  return sx1276;
#elif defined(MS_RADIO_SX1262)
  static Sx1262 drv(board::profile());
  return drv;
#else
  static Sx1276 drv(board::profile());
  return drv;
#endif
}

}  // namespace radio
