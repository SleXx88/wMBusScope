#pragma once
// BOOT button of self-built hardware (GPIO 0): held for 10 to 30 seconds and
// released, it resets the network settings only and opens the setup WLAN again
// (D51). Way back without display and USB after a changed WLAN password.

#include <stdint.h>

namespace board {
void bootButtonLoop(uint32_t now_ms);  // Arduino loop task
}
