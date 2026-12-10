#pragma once
// Self-built hardware (PLAN_EIGENBAU): radio chip and pins and the pins of an
// SD card are set by the user at runtime and stored in NVS "ms_hw". Only in builds with MS_BOARD_CUSTOM;
// on the fixed board profiles all functions report "not supported".
//
// No radio pin is touched before a wiring has been entered. A new wiring is
// tried at the next boot and only kept if the chip answers, the wiring test
// passes and the device then runs for kStableMs; otherwise the previous one
// stays active (state machine in lib/hwcfg).

#include <ArduinoJson.h>
#include <stdint.h>

#include "radio/driver.h"

namespace board {

struct HwResult {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

// Load the wiring and fill the runtime profile. First thing in setup() that
// depends on pins; drives nothing itself.
void customBegin();
// Evaluate the candidate after the probe. Returns true if the device must
// restart to go back to the previous wiring (result already stored).
bool customCheckTrial(radio::Driver& drv, const radio::ProbeResult& probe);
// Confirms the candidate once the device has been stable (Arduino loop task).
void customLoop(uint32_t uptime_ms);
// GPIO belongs to the active or the candidate wiring.
bool customReserves(int pin);

void customFillStatus(JsonObject o, bool with_gpio);
// Store a candidate (partial objects change single fields). restart is set if
// the caller has to restart the device for the test.
HwResult customSet(JsonObjectConst in, JsonObject out, bool& restart);
HwResult customTest(JsonObject out, bool& restart);   // test the current wiring again
HwResult customDiscard();                             // forget a failed candidate, no restart
HwResult customReset(JsonObject out, bool& restart);  // forget the radio wiring
// Configuration backup (D65): active radio wiring ("radio", customSet() form)
// and SD pins ("sd", customSetSd() form). Nothing on the fixed board profiles.
void customFillBackup(JsonObject o);
// Pins of the SD card, all -1 = no card reader. Used from the next start on.
HwResult customSetSd(JsonObjectConst in, JsonObject out, bool& restart);

}  // namespace board
