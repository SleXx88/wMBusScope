#pragma once
// Status display (SSD1306 / SH1106, I2C) with configurable pages, on-time,
// night mode and an optional push button. Runs in its own low priority task
// on core 0; the radio and processor tasks never call into this module.
//
//  * Hardware: the board profile's OLED or a custom one (driver, size, SDA,
//    SCL, optional RST, I2C address, clock). Pins are validated against the
//    board profile (radio, SD, battery ADC), the ESP32 flash pins and, on
//    ESP32-PICO, GPIO16/17. GPIO12 (flash voltage strapping) is refused.
//    Only the optional RST line is ever driven as an output.
//  * The button pin is only read (INPUT, optional internal pull).
//  * Settings live in NVS "ms_disp" and apply live (no restart).
//  * The generated AP password is shown only during initial setup, like a
//    router label (unchanged behaviour).

#include <ArduinoJson.h>
#include <stdint.h>

#include "core/system_info.h"

namespace display {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

// Early boot: load settings, pulse the reset line if configured, probe the
// I2C address. Updates the hardware diagnosis (kept by reference).
void probe(core::HwDiag& d);
// Start the display task (not in safe mode).
bool begin();
// GPIO used by the display (I2C, reset) or its button (for the LED pin check).
bool usesPin(int pin);

// with_gpio: include the GPIO overview (4.6 KB on the ESP32; only the settings
// form needs it, not the 2 s state refresh of the web UI).
void fillStatus(JsonObject o, bool with_gpio = true);
// Short state: on|off|disabled|not_found|no_hardware|starting
const char* stateString();
Result applyConfig(JsonObjectConst in);
// "next", "prev", "wake", "off", "test"
Result action(const char* a);
// I2C bus scan on the given pins (default: current) as an asynchronous job.
uint32_t startScan(JsonObjectConst in, Result& r);
bool fillScanJob(uint32_t id, JsonObject o);

}  // namespace display
