#include "boot_button.h"

#ifdef MS_BOARD_CUSTOM

#include <Arduino.h>

#include "api/serial_api.h"
#include "app_context.h"
#include "board/status_led.h"
#include "core/gpio_check.h"
#include "display/oled.h"
#include "network/net_manager.h"

namespace board {
namespace {
constexpr int kPin = 0;
constexpr uint32_t kHoldMinMs = 10000;
// GPIO 0 also hangs on the DTR/RTS circuit of USB bridges: a terminal program
// can hold it LOW as long as it is open. Only a release within this time counts.
constexpr uint32_t kHoldMaxMs = 30000;
bool g_input = false;
uint32_t g_down_since = 0;
}  // namespace

void bootButtonLoop(uint32_t now) {
  if (app::ctx().safe_mode || !net::ready()) return;
  // Used for something else (radio, SD card, display button, LED): no button.
  if (core::gpioProblem(kPin, false) || display::usesPin(kPin) || led::pin() == kPin) {
    g_input = false;
    g_down_since = 0;
    return;
  }
  if (!g_input) {
    pinMode(kPin, INPUT_PULLUP);
    g_input = true;
    return;
  }
  if (digitalRead(kPin) == LOW) {
    if (!g_down_since) g_down_since = now | 1;
    return;
  }
  const uint32_t held = g_down_since ? now - g_down_since : 0;
  g_down_since = 0;
  if (held < kHoldMinMs || held > kHoldMaxMs) return;
  api::serialLog("warn", "BOOT button held for %lu s: network reset", static_cast<unsigned long>(held / 1000));
  net::resetNetwork();
}

}  // namespace board

#else
namespace board {
void bootButtonLoop(uint32_t) {}
}  // namespace board
#endif
