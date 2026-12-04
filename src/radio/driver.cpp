#include "driver.h"

#include "board_profile.h"
#if defined(MS_RADIO_SX1262)
#include "sx1262.h"
#else
#include "sx1276.h"
#endif

namespace radio {

// One driver per board profile, chosen by the build environment (MS_RADIO_*).
Driver& boardDriver() {
#if defined(MS_RADIO_SX1262)
  static Sx1262 drv(board::kProfile);
#else
  static Sx1276 drv(board::kProfile);
#endif
  return drv;
}

}  // namespace radio
