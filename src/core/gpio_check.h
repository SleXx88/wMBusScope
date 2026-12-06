#pragma once
// Validation of user-selectable GPIOs (display I2C/reset, display button,
// status LED). Chip-aware: the classic ESP32 and the ESP32-S3 have different
// flash, PSRAM, USB and input-only pins (0.9.14: the display used the classic
// rules on the Heltec V4 and offered the S3's flash pins 26–32).
//
// Never drives a pin; it only says whether a pin may be used.

#include <stdint.h>

namespace core {

// Error text (German, for the UI) or nullptr if the pin can be used.
// need_output: the pin must be able to drive (I2C lines, reset, LED).
// Includes the pins of the board profile (radio, SD, battery ADC, RF front end,
// Vext).
const char* gpioProblem(int pin, bool need_output);
// Same for the chip and module alone, without the pins used by the board or the
// radio settings (check of a new radio wiring).
const char* gpioChipProblem(int pin, bool need_output);
// Hint for a usable pin (strapping pin, no internal pull, board LED) or nullptr.
const char* gpioWarning(int pin);
// Pin has internal pull-up/pull-down resistors.
bool gpioHasPull(int pin);
// Highest GPIO number of this chip (39 on the ESP32, 48 on the ESP32-S3).
int gpioMax();

}  // namespace core
