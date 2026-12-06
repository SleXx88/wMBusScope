#include "frontend.h"

#include <Arduino.h>

#include "board_profile.h"

namespace board {
namespace {

FrontendState g_state;

// Heltec WiFi LoRa 32 V4 (sources: Heltec wiki "FEM Control Pins", hardware
// update log V4.3.1; meshtastic heltec_v4/variant.h; MeshCore
// heltec_v4/LoRaFEMControl.cpp):
//   GPIO7  VFEM_Ctrl  LDO of the FEM, HIGH = on (also has a pull-up)
//   GPIO2  CSD        chip enable, HIGH = on
//   V4.2 GC1109:   CTX <- SX1262 DIO2 (LOW in RX), CPS = GPIO46 (don't care in RX, LOW = no PA)
//   V4.3 KCT8103L: CPS <- SX1262 DIO2,             CTX = GPIO5 (LOW = RX through LNA, HIGH = bypass)
// Detection: with the FEM powered, CSD idles HIGH on the KCT8103L (internal
// pull-up) and LOW on the GC1109 (internal pull-down).
constexpr uint8_t kHeltecVfem = 7;
constexpr uint8_t kHeltecCsd = 2;
constexpr uint8_t kHeltecKctCtx = 5;
constexpr uint8_t kHeltecGcCps = 46;

void initHeltecV4() {
  pinMode(kHeltecVfem, OUTPUT);
  digitalWrite(kHeltecVfem, HIGH);
  delay(1);  // FEM start-up after power-on
  pinMode(kHeltecCsd, INPUT);
  delay(1);
  const bool kct = digitalRead(kHeltecCsd) == HIGH;
  pinMode(kHeltecCsd, OUTPUT);
  digitalWrite(kHeltecCsd, HIGH);
  if (kct) {
    pinMode(kHeltecKctCtx, OUTPUT);
#ifdef MS_KCT_LNA_BYPASS
    // A/B test only (ISSUE_HELTEC_EMPFANG candidate 5): RX bypassing the LNA.
    digitalWrite(kHeltecKctCtx, HIGH);
#else
    digitalWrite(kHeltecKctCtx, LOW);  // RX through the LNA
#endif
    g_state.type = "KCT8103L";
  } else {
    pinMode(kHeltecGcCps, OUTPUT);
    digitalWrite(kHeltecGcCps, LOW);   // never the full PA path
    g_state.type = "GC1109";
  }
#ifdef MS_KCT_LNA_BYPASS
  g_state.lna = !kct;  // GC1109 RX is always through its LNA
#else
  g_state.lna = true;  // GC1109 RX is always through its LNA
#endif
  g_state.source = "csd_idle_level";
}

}  // namespace

void powerOnPeripherals() {
  const Profile& p = profile();
  if (p.vext < 0) return;
  pinMode(p.vext, OUTPUT);
  digitalWrite(p.vext, p.vext_on_low ? LOW : HIGH);
  delay(5);  // let the OLED supply settle before I2C
}

void initFrontend() {
  switch (profile().frontend) {
    case Frontend::None:
      // Radio modules with their own antenna switch: receive path on, transmit
      // path off, for good (receive-only device).
      if (profile().radio_txen >= 0) {
        pinMode(profile().radio_txen, OUTPUT);
        digitalWrite(profile().radio_txen, LOW);
      }
      if (profile().radio_rxen >= 0) {
        pinMode(profile().radio_rxen, OUTPUT);
        digitalWrite(profile().radio_rxen, HIGH);
        g_state.type = "rxen";
        g_state.source = "settings";
      }
      break;
    case Frontend::HeltecV4: initHeltecV4(); break;
  }
}

const FrontendState& frontend() { return g_state; }

}  // namespace board
