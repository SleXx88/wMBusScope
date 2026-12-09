#include "power.h"

#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <math.h>

#include <utility>

#include "api/serial_api.h"
#include "board_profile.h"

// PMU registers (X-Powers AXP192 and AXP2101 datasheets; addresses and scale
// factors as used by lewisxhe/XPowersLib, MIT). Only the registers below are
// read; the only ones written are the supply switches and voltages of the
// radio, GPS and OLED rails and the ADC enable bits.

namespace power {
namespace {

constexpr uint8_t kAddr = 0x34;  // both chips
constexpr uint8_t kIdAxp192 = 0x03, kIdAxp2101 = 0x4A;
constexpr uint32_t kPollMs = 3000;
constexpr uint32_t kI2cHz = 400000;

// AXP192
constexpr uint8_t A1_STATUS = 0x00;    // b5 VBUS present, b2 battery current direction (1 = charging)
constexpr uint8_t A1_CHG = 0x01;       // b6 charging, b5 battery present
constexpr uint8_t A1_PWR_OUT = 0x12;   // b0 DCDC1, b1 DCDC3 (ESP32), b2 LDO2, b3 LDO3, b4 DCDC2, b6 EXTEN
constexpr uint8_t A1_DCDC1_V = 0x26;   // b6..0: 700 mV + 25 mV * n
constexpr uint8_t A1_LDO23_V = 0x28;   // b7..4 LDO2, b3..0 LDO3: 1800 mV + 100 mV * n
constexpr uint8_t A1_VBUS_V = 0x5A;    // 0x5A..0x5F: VBUS voltage, VBUS current, die temperature (12 bit each)
constexpr uint8_t A1_BAT_V = 0x78;     // 0x78..0x7F: battery voltage, charge current, discharge current, APS voltage
constexpr uint8_t A1_ADC_EN1 = 0x82;   // b7 bat V, b6 bat I, b3 VBUS V, b2 VBUS I, b1 APS V
constexpr uint8_t A1_ADC_EN2 = 0x83;   // b7 die temperature
// AXP2101
constexpr uint8_t A2_STATUS1 = 0x00;   // b5 VBUS good, b3 battery present
constexpr uint8_t A2_STATUS2 = 0x01;   // b6..5 current direction (01 charge, 10 discharge), b3 VBUS not in use, b2..0 charger state (100 = done)
constexpr uint8_t A2_GAUGE = 0x18;     // b3 fuel gauge on
constexpr uint8_t A2_ADC_EN = 0x30;    // b0 bat V, b2 VBUS V, b3 VSYS, b4 die temperature
constexpr uint8_t A2_ADC = 0x34;       // 0x34..0x3D: bat V, TS, VBUS V, VSYS, die temperature (14 bit each)
constexpr uint8_t A2_BAT_DET = 0x68;   // b0 battery detection on
constexpr uint8_t A2_LDO_ON = 0x90;    // b1 ALDO2 (radio), b2 ALDO3 (GPS)
constexpr uint8_t A2_ALDO2_V = 0x93;   // b4..0: 500 mV + 100 mV * n
constexpr uint8_t A2_PERCENT = 0xA4;

Source g_src = Source::None;
uint8_t g_chip = 0;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Reading g_last;            // published (g_mux)
uint32_t g_next_poll = 0;  // display task only
uint32_t g_errors = 0;
float g_adc_avg = 0;       // smoothed ADC battery voltage in mV, 0 = none yet

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool rd(TwoWire& w, uint8_t reg, uint8_t* buf, uint8_t n) {
  w.beginTransmission(kAddr);
  w.write(reg);
  if (w.endTransmission(false) != 0) return false;
  if (w.requestFrom(kAddr, n) != n) return false;
  for (uint8_t i = 0; i < n; ++i) buf[i] = static_cast<uint8_t>(w.read());
  return true;
}

bool wr(TwoWire& w, uint8_t reg, uint8_t v) {
  w.beginTransmission(kAddr);
  w.write(reg);
  w.write(v);
  return w.endTransmission() == 0;
}

bool setBits(TwoWire& w, uint8_t reg, uint8_t set, uint8_t clear) {
  uint8_t v;
  if (!rd(w, reg, &v, 1)) return false;
  const uint8_t n = static_cast<uint8_t>((v | set) & ~clear);
  return n == v || wr(w, reg, n);
}

inline uint16_t h8l4(const uint8_t* b) { return static_cast<uint16_t>((b[0] << 4) | (b[1] & 0x0F)); }
inline uint16_t h8l5(const uint8_t* b) { return static_cast<uint16_t>((b[0] << 5) | (b[1] & 0x1F)); }
inline uint16_t h5l8(const uint8_t* b) { return static_cast<uint16_t>(((b[0] & 0x1F) << 8) | b[1]); }
inline uint16_t h6l8(const uint8_t* b) { return static_cast<uint16_t>(((b[0] & 0x3F) << 8) | b[1]); }

// ---- set-up at boot ---------------------------------------------------------------

// Radio (LDO2) and OLED header (DCDC1) on at 3.3 V, GPS (LDO3) and the unused
// DCDC2 off. DCDC3 feeds the ESP32 and is never touched.
bool setupAxp192(TwoWire& w) {
  uint8_t out;
  if (!rd(w, A1_PWR_OUT, &out, 1)) return false;
  uint8_t v;
  bool ok = rd(w, A1_LDO23_V, &v, 1) && (((v >> 4) == 0x0F) || wr(w, A1_LDO23_V, static_cast<uint8_t>(0xF0 | (v & 0x0F))));
  ok = ok && rd(w, A1_DCDC1_V, &v, 1) && (((v & 0x7F) == 104) || wr(w, A1_DCDC1_V, static_cast<uint8_t>((v & 0x80) | 104)));
  const uint8_t want = static_cast<uint8_t>(((out | 0x01 | 0x04) & ~(0x08 | 0x10)) | (out & 0x02));
  ok = ok && (want == out || wr(w, A1_PWR_OUT, want));
  ok = ok && setBits(w, A1_ADC_EN1, 0xCE, 0) && setBits(w, A1_ADC_EN2, 0x80, 0);
  if (!(out & 0x04)) delay(10);  // radio was unpowered: power-on reset of the SX127x/SX126x
  return ok;
}

// Radio (ALDO2) on at 3.3 V, GPS (ALDO3) off; ADC channels, battery detection
// and fuel gauge on. DCDC1 feeds the ESP32 and is never touched.
bool setupAxp2101(TwoWire& w) {
  uint8_t on;
  if (!rd(w, A2_LDO_ON, &on, 1)) return false;
  uint8_t v;
  bool ok = rd(w, A2_ALDO2_V, &v, 1) && (((v & 0x1F) == 28) || wr(w, A2_ALDO2_V, static_cast<uint8_t>((v & 0xE0) | 28)));
  ok = ok && setBits(w, A2_LDO_ON, 0x02, 0x04);
  ok = ok && setBits(w, A2_ADC_EN, 0x1D, 0) && setBits(w, A2_BAT_DET, 0x01, 0) && setBits(w, A2_GAUGE, 0x08, 0);
  if (!(on & 0x02)) delay(10);
  return ok;
}

adc_attenuation_t attenFor(float divider) {
  // Largest expected pin voltage: 4.4 V battery through the divider.
  const float mv = 4400.0f / divider;
  if (mv <= 1100) return ADC_2_5db;
  if (mv <= 1600) return ADC_6db;
  return ADC_11db;
}

// ---- readings (display task) ------------------------------------------------------

bool readAxp192(TwoWire& w, Reading& r) {
  uint8_t st[2], out, a[6], b[8];
  if (!rd(w, A1_STATUS, st, 2) || !rd(w, A1_PWR_OUT, &out, 1) || !rd(w, A1_VBUS_V, a, 6) || !rd(w, A1_BAT_V, b, 8))
    return false;
  r.usb_present = (st[0] & 0x20) ? 1 : 0;
  if (r.usb_present) {
    r.usb_mv = static_cast<uint16_t>(lroundf(h8l4(a) * 1.7f));
    r.usb_ma = static_cast<int16_t>(lroundf(h8l4(a + 2) * 0.375f));
  }
  r.temp_c10 = static_cast<int16_t>(static_cast<int>(h8l4(a + 4)) - 1447);
  r.sys_mv = static_cast<uint16_t>(lroundf(h8l4(b + 6) * 1.4f));
  r.bat_present = (st[1] & 0x20) ? 1 : 0;
  if (r.bat_present) {
    r.bat_mv = static_cast<uint16_t>(lroundf(h8l4(b) * 1.1f));
    const bool charging = st[1] & 0x40;
    const int chg = static_cast<int>(lroundf(h8l5(b + 2) * 0.5f));
    const int dis = static_cast<int>(lroundf(h8l5(b + 4) * 0.5f));
    r.bat_ma_valid = true;
    r.bat_ma = static_cast<int16_t>((st[0] & 0x04) ? chg : -dis);
    if (charging) r.charge = Charge::Charging;
    else if (!r.usb_present) r.charge = Charge::Discharging;
    // The AXP192 has no "done" flag: charging ended with USB present near the
    // charge voltage counts as full.
    else r.charge = r.bat_mv >= 4100 ? Charge::Full : Charge::NotCharging;
  }
  r.radio_on = (out & 0x04) ? 1 : 0;
  r.gps_on = (out & 0x08) ? 1 : 0;
  r.oled_on = (out & 0x01) ? 1 : 0;
  return true;
}

bool readAxp2101(TwoWire& w, Reading& r) {
  uint8_t st[2], on, a[10];
  if (!rd(w, A2_STATUS1, st, 2) || !rd(w, A2_LDO_ON, &on, 1) || !rd(w, A2_ADC, a, 10)) return false;
  r.usb_present = ((st[0] & 0x20) && !(st[1] & 0x08)) ? 1 : 0;
  if (r.usb_present) r.usb_mv = h6l8(a + 4);
  r.sys_mv = h6l8(a + 6);
  r.temp_c10 = static_cast<int16_t>(lroundf((22.0f + (7274.0f - h6l8(a + 8)) / 20.0f) * 10.0f));
  r.bat_present = (st[0] & 0x08) ? 1 : 0;
  if (r.bat_present) {
    r.bat_mv = h5l8(a);
    uint8_t pct;
    if (rd(w, A2_PERCENT, &pct, 1) && pct <= 100) r.bat_percent = static_cast<int8_t>(pct);
    const uint8_t dir = (st[1] >> 5) & 0x03, chg = st[1] & 0x07;
    if (chg == 0x04) r.charge = Charge::Full;
    else if (dir == 0x01) r.charge = Charge::Charging;
    else if (dir == 0x02 || !r.usb_present) r.charge = Charge::Discharging;
    else r.charge = Charge::NotCharging;
  }
  r.radio_on = (on & 0x02) ? 1 : 0;
  r.gps_on = (on & 0x04) ? 1 : 0;
  return true;
}

bool readAdc(Reading& r) {
  const auto& p = board::profile();
  if (p.bat_ctrl >= 0) {
    digitalWrite(p.bat_ctrl, p.bat_ctrl_on_high ? HIGH : LOW);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  uint32_t sum = 0;
  for (int i = 0; i < 16; ++i) sum += analogReadMilliVolts(p.bat_adc);
  if (p.bat_ctrl >= 0) digitalWrite(p.bat_ctrl, p.bat_ctrl_on_high ? LOW : HIGH);
  const float mv = sum / 16.0f * p.bat_divider;
  g_adc_avg = g_adc_avg <= 0 ? mv : g_adc_avg * 0.7f + mv * 0.3f;
  r.bat_mv = static_cast<uint16_t>(lroundf(g_adc_avg));
  return true;
}

void publish(const Reading& r) {
  portENTER_CRITICAL(&g_mux);
  g_last = r;
  portEXIT_CRITICAL(&g_mux);
}

}  // namespace

void begin() {
  const auto& p = board::profile();
  if (p.pmu == board::Pmu::Axp && p.i2c_sda >= 0 && p.i2c_scl >= 0) {
    Wire.begin(p.i2c_sda, p.i2c_scl, kI2cHz);
    Wire.setTimeOut(20);
    uint8_t id = 0;
    bool ok = false;
    if (rd(Wire, 0x03, &id, 1)) {
      g_chip = id;
      if (id == kIdAxp192) {
        g_src = Source::Axp192;
        ok = setupAxp192(Wire);
      } else if (id == kIdAxp2101) {
        g_src = Source::Axp2101;
        ok = setupAxp2101(Wire);
      }
    }
    Wire.end();
    if (g_src == Source::None)
      api::serialLog("warn", "pmu: no AXP192/AXP2101 at 0x34 (id 0x%02X), radio supply unchanged", id);
    else
      api::serialLog(ok ? "info" : "warn", "pmu %s: radio supply on, gps off%s", toString(g_src), ok ? "" : " (write failed)");
  }
  if (g_src == Source::None && p.bat_adc >= 0) {
    g_src = Source::Adc;
    analogSetPinAttenuation(p.bat_adc, attenFor(p.bat_divider));
    if (p.bat_ctrl >= 0) {
      pinMode(p.bat_ctrl, OUTPUT);
      digitalWrite(p.bat_ctrl, p.bat_ctrl_on_high ? LOW : HIGH);  // divider off between readings
    }
  }
  Reading r;
  r.source = g_src;
  publish(r);
}

void poll(uint32_t now, int8_t wire_sda, int8_t wire_scl) {
  if (g_src == Source::None || static_cast<int32_t>(now - g_next_poll) < 0) return;
  g_next_poll = now + kPollMs;
  Reading r;
  r.source = g_src;
  bool ok;
  if (g_src == Source::Adc) {
    ok = readAdc(r);
  } else {
    const auto& p = board::profile();
    // Wire belongs to the display task. Display on the PMU's pins: same bus.
    // Display elsewhere: the second controller. No display: Wire for the read.
    TwoWire* bus = &Wire;
    bool own = true;
    if (wire_sda == p.i2c_sda && wire_scl == p.i2c_scl) own = false;
    else if (wire_sda >= 0) bus = &Wire1;
    if (own) {
      bus->begin(p.i2c_sda, p.i2c_scl, kI2cHz);
      bus->setTimeOut(20);
    }
    ok = g_src == Source::Axp192 ? readAxp192(*bus, r) : readAxp2101(*bus, r);
    if (own) bus->end();
  }
  if (ok) {
    r.valid = true;
    r.at_ms = now;
  } else {
    ++g_errors;
    portENTER_CRITICAL(&g_mux);
    r.at_ms = g_last.at_ms;  // keep the age of the last good reading
    portEXIT_CRITICAL(&g_mux);
  }
  r.read_errors = g_errors;
  publish(r);
}

bool available() { return g_src != Source::None; }
Source source() { return g_src; }
uint8_t pmuChipId() { return g_chip; }

Reading read() {
  portENTER_CRITICAL(&g_mux);
  const Reading r = g_last;
  portEXIT_CRITICAL(&g_mux);
  return r;
}

bool pmuPin(int pin) {
  const auto& p = board::profile();
  if (p.pmu == board::Pmu::None || pin < 0) return false;
  // I2C shared with the OLED, interrupt line GPIO35 on the T-Beam
  return pin == p.i2c_sda || pin == p.i2c_scl || pin == 35;
}

const char* toString(Source s) {
  switch (s) {
    case Source::Adc: return "adc";
    case Source::Axp192: return "AXP192";
    case Source::Axp2101: return "AXP2101";
    default: return "none";
  }
}

const char* toString(Charge c) {
  switch (c) {
    case Charge::Charging: return "charging";
    case Charge::Full: return "full";
    case Charge::NotCharging: return "not_charging";
    case Charge::Discharging: return "discharging";
    default: return "unknown";
  }
}

void fill(JsonObject o, bool brief) {
  const Reading r = read();
  o["source"] = toString(r.source);
  if (r.source == Source::None) return;
  o["valid"] = r.valid;
  if (r.at_ms) o["age_ms"] = nowMs() - r.at_ms;
  JsonObject b = o["battery"].to<JsonObject>();
  if (r.bat_present < 0) b["present"] = nullptr;
  else b["present"] = r.bat_present == 1;
  if (r.bat_mv) b["voltage_v"] = serialized(String(r.bat_mv / 1000.0f, r.source == Source::Adc ? 2 : 3));
  if (r.bat_percent >= 0) b["percent"] = r.bat_percent;
  b["state"] = toString(r.charge);
  if (r.bat_ma_valid) b["current_ma"] = r.bat_ma;
  // ADC: the eFuse-calibrated ESP32 ADC and resistor tolerance, roughly ±3 %.
  b["measured_by"] = r.source == Source::Adc ? "adc" : "pmu";
  if (r.usb_present >= 0) {  // PMU only: the ADC does not see USB
    JsonObject u = o["usb"].to<JsonObject>();
    u["present"] = r.usb_present == 1;
    if (!brief && r.usb_mv) u["voltage_v"] = serialized(String(r.usb_mv / 1000.0f, 2));
    if (!brief && r.usb_ma >= 0) u["current_ma"] = r.usb_ma;
  }
  if (brief) return;
  if (r.sys_mv) o["system_voltage_v"] = serialized(String(r.sys_mv / 1000.0f, 2));
  if (r.temp_c10 != INT16_MIN) o["pmu_temperature_c"] = serialized(String(r.temp_c10 / 10.0f, 1));
  if (r.source != Source::Adc) {
    char id[5];
    snprintf(id, sizeof(id), "0x%02X", g_chip);
    o["pmu_chip_id"] = id;
    JsonObject s = o["supplies"].to<JsonObject>();
    for (auto [k, v] : {std::pair<const char*, int8_t>{"radio", r.radio_on}, {"gps", r.gps_on}, {"oled", r.oled_on}}) {
      if (v < 0) continue;
      s[k] = v == 1;
    }
  } else {
    o["adc_gpio"] = board::profile().bat_adc;
  }
  o["read_errors"] = r.read_errors;
}

}  // namespace power
