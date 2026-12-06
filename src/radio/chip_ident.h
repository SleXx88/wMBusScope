#pragma once
// Names the transceiver on the configured SPI pins when the expected one does
// not answer (self-built hardware only). Identification registers only.

#include "board_profile.h"
#include "hwcfg.h"

namespace radio {

hwcfg::Found identifyChip(const board::Profile& p);

}  // namespace radio
