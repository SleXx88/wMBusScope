#pragma once
// Status LED (decision D28). Shows at a glance what the device is doing,
// without the display or the web UI:
//
//   own telegram received     one clear flash (120 ms)
//   radio activity (optional) faint flicker on every CRC-valid frame
//   heartbeat (optional)      short glow every 5 s
//   reception stopped         long pulse every 4 s
//   no home WLAN (> 30 s)     double flash every 3 s
//   initial setup (AP)        slow blink, 1 s on / 1 s off
//   radio error               fast blink, 2 Hz
//   safe mode                 triple flash every 2 s
//   "find device"             very fast blink (4 Hz) for 15 s, from the web UI
//
// Pin: the board profile's LED, or a custom GPIO for boards without a known
// LED (validated by core::gpioProblem, never a radio/SD/display pin). PWM
// (LEDC) for the brightness, night switch-off with the local time.
//
// No own task (0.9.15): the 10 ms pattern runs as esp_timer callback, the slow
// part in loopOnce() on the Arduino loop task. Both only read counters and
// states; the radio and processor tasks never call into this module.

#include <ArduinoJson.h>

namespace led {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

// Load settings and start the 10 ms timer (also in safe mode: the LED then shows it).
void begin(bool safe_mode);
// Slow part (states, configuration, night time), from the Arduino loop task.
void loopOnce();
void fillStatus(JsonObject o);
// Short state: on|off|night|disabled|no_hardware
const char* stateString();
Result applyConfig(JsonObjectConst in);
// "locate" (blink fast for 15 s), "stop"
Result action(const char* a);
// GPIO currently driven by the LED, -1 if none (for pin checks elsewhere).
int pin();

}  // namespace led
