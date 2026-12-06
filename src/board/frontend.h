#pragma once
// Board power switches and RF front end (PLAN_HARDWARE phase 4/6).
//
// The pins and levels come from the board profile; the radio driver never
// touches them. Only receive paths are ever selected: no PA/TX state exists.

#include <stdint.h>

namespace board {

struct FrontendState {
  const char* type = "none";  // "none", "GC1109", "KCT8103L", "rxen"
  bool lna = false;           // RX path through the front end's LNA
  const char* source = "profile";  // how the type was determined
};

// Switch on Vext (OLED and peripheral supply) if the profile has it. Call
// before probing the display.
void powerOnPeripherals();

// Power the RF front end and select its receive path. Call once in setup()
// before the radio is probed.
void initFrontend();

const FrontendState& frontend();

}  // namespace board
