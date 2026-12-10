#pragma once
// Battery and supply of the device itself (1.0.0-beta.7). Not to be confused
// with the battery flags of the meters (scanner::batteryWarning).
//
// Sources, chosen from the board profile:
//  * PMU: X-Powers AXP192 (LILYGO T-Beam V1.0/V1.1) or AXP2101 (T-Beam V1.2)
//    on the board's I2C bus, told apart by the chip ID at boot. Battery
//    voltage, charge state, USB voltage, system voltage and chip temperature;
//    battery and USB current from the AXP192, the fuel gauge percentage from
//    the AXP2101. The values are the chip's own measurements.
//  * ADC: battery voltage through the board's divider (profile bat_adc and
//    bat_divider, optionally switched on with bat_ctrl). Voltage only: the
//    ADC cannot tell whether a battery is connected (without one the charger
//    output is measured), and no percentage is derived from a voltage.
//
// begin() runs in setup() before the radio is probed: on PMU boards it switches
// the radio supply on and the GPS supply off (the firmware does not use GPS).
// Charge current and charge voltage of the PMU are left as they are.
// poll() runs in the display task, the only other user of the I2C bus (D-power
// in docs/dev/DECISIONS.md). The radio and processor tasks never call into this module.

#include <ArduinoJson.h>
#include <stdint.h>

namespace power {

enum class Source : uint8_t { None, Adc, Axp192, Axp2101 };
enum class Charge : uint8_t { Unknown, Charging, Full, NotCharging, Discharging };

struct Reading {
  Source source = Source::None;
  bool valid = false;       // the newest poll succeeded
  uint32_t at_ms = 0;       // uptime of the newest successful poll
  // Battery
  int8_t bat_present = -1;  // -1 unknown (ADC), 0 no, 1 yes
  uint16_t bat_mv = 0;      // 0 = no value
  int8_t bat_percent = -1;  // fuel gauge (AXP2101), -1 = none
  Charge charge = Charge::Unknown;
  bool bat_ma_valid = false;
  int16_t bat_ma = 0;       // + into the battery, - out of it (AXP192)
  // Input
  int8_t usb_present = -1;  // -1 unknown
  uint16_t usb_mv = 0;
  int16_t usb_ma = -1;      // -1 = no value (AXP192 only)
  uint16_t sys_mv = 0;      // PMU output / system voltage, 0 = no value
  int16_t temp_c10 = INT16_MIN;  // PMU die temperature in 0.1 °C
  // Supply switches of the PMU: -1 unknown, 0 off, 1 on
  int8_t radio_on = -1, gps_on = -1, oled_on = -1;
  uint32_t read_errors = 0;  // failed polls since boot
};

// setup(), before the radio probe and before the display probe.
void begin();
// From the display task. wire_sda/wire_scl: the pins the display drives on
// Wire at the moment, -1 if Wire is free. Rate limited internally.
void poll(uint32_t now_ms, int8_t wire_sda, int8_t wire_scl);
// A source exists (PMU found or ADC in the profile).
bool available();
Source source();
Reading read();
const char* toString(Source s);
const char* toString(Charge c);
// Chip ID read at boot (0 = no PMU answered), for the diagnosis.
uint8_t pmuChipId();
// The GPIO belongs to the PMU (I2C, interrupt) on this board.
bool pmuPin(int pin);

// "power" object of /status, /power and the WebSocket status event.
// brief: battery and USB only.
void fill(JsonObject o, bool brief);

}  // namespace power
