#pragma once
// wMBusScope board profiles.
//
// Sources:
//  * Xinyuan-LilyGO/LilyGo-LoRa-Series, examples/Factory/utilities.h (MIT,
//    last-update 2025-07-07) – T3 V1.3, T3 V1.6(.1)
//  * PlatformIO espressif32 variants ttgo-lora32-v1 / ttgo-lora32-v2 /
//    ttgo-lora32-v21new (Arduino-ESP32 2.0.17) – LoRa32 V1.0, V2.0
//  * Heltec WiFi LoRa 32 V4: Heltec wiki "LNA Guide / FEM Control Pins" and
//    hardware update log (V4.3.1), meshtastic/firmware@4dc5fee
//    variants/esp32s3/heltec_v4/variant.h, meshcore-dev/meshcore@75b04ef
//    variants/heltec_v4/LoRaFEMControl.cpp, Arduino-ESP32 2.0.17 variant
//    heltec_wifi_lora_32_V3 (OLED/Vext, same on V4)
//  * Untested profiles added in 1.0.0-beta.2 (no hardware at hand), each from
//    two sources that agree:
//    - Heltec WiFi LoRa 32 V1 / V2 / V3: Arduino-ESP32 2.0.17 variants
//      heltec_wifi_lora_32(_V2/_V3) and meshtastic/firmware variants
//      heltec_v1, heltec_v2.1, heltec_v3 (checked 2026-12-05)
//    - LILYGO T3-S3 V1.x and T3 V1.6.1 TCXO: LilyGo-LoRa-Series utilities.h
//      (2025-07-07) and meshtastic/firmware variant tlora_t3s3_v1
//
//  * LILYGO T-Beam V1.x (1.0.0-beta.7, no hardware at hand): LilyGo-LoRa-Series
//    utilities.h and LoRaBoards.cpp (2026-08) and meshtastic/firmware
//    variants/esp32/tbeam/variant.h (checked 2026-12-09); PMU registers from
//    the AXP192/AXP2101 datasheets as used by lewisxhe/XPowersLib (MIT)
//
// A pin value of -1 means "not present / not connected in this profile".
// No GPIO in this file is driven as an output except the documented radio
// RESET / CS lines, the SX1276 TCXO enable line, the OLED reset line, the
// Vext power switch, the battery divider switch (bat_ctrl), the RF
// front-end control pins (board/frontend.cpp) and the status LED
// (board/status_led.cpp) where a profile names them.
//
// Self-built hardware (MS_BOARD_CUSTOM) has no fixed profile: radio chip and
// pins come from the settings at boot (board/custom_hw.cpp).

#include <stdint.h>

namespace board {

// RF front end between radio and antenna that needs GPIO control for RX.
enum class Frontend : uint8_t {
  None,      // direct antenna path (or switch driven by the radio itself)
  HeltecV4,  // GC1109 (V4.2) or KCT8103L (V4.3), detected at boot, see board/frontend.cpp
};

// Power management IC on the board's I2C bus (i2c_sda/i2c_scl), see board/power.cpp.
enum class Pmu : uint8_t {
  None,
  Axp,  // X-Powers AXP192 or AXP2101, told apart by the chip ID at boot
};

struct Profile {
  const char* id;            // stable profile id (== PlatformIO env name)
  const char* name;          // human readable
  const char* radio_family;  // "SX1276" / "SX1262", self-built hardware also "CC1101"
  // Radio SPI
  int8_t radio_sck, radio_miso, radio_mosi, radio_cs, radio_rst;
  int8_t radio_dio0, radio_dio1, radio_dio2;  // CC1101: dio1 = GDO0 or GDO2
  int8_t radio_busy;         // SX126x only
  int8_t radio_tcxo_en;      // TCXO enable, -1 if none
  // OLED (SSD1306 128x64, I2C)
  int8_t i2c_sda, i2c_scl, oled_rst;
  // SD card (separate SPI bus on T3 V1.6 / LoRa32 V2.0)
  int8_t sd_sck, sd_miso, sd_mosi, sd_cs;
  // Misc
  int8_t led;                // status LED (on = HIGH), -1 if unknown
  int8_t bat_adc;            // battery ADC, -1 if none
  float bat_divider;         // Vbat = Vadc * divider
  bool sd_shares_radio_spi;
  // ---- SX126x and newer boards (defaults keep the SX1276 profiles unchanged) ----
  uint8_t sx126x_tcxo = 0;     // SetDIO3AsTcxoCtrl voltage code, 0 = no TCXO (0x02 = 1.8 V)
  bool sx126x_dio2_rf_switch = false;  // DIO2 drives the RX/TX switch (SetDIO2AsRfSwitchCtrl)
  int8_t vext = -1;            // switched supply for OLED/peripherals, -1 = none
  bool vext_on_low = true;     // level that switches Vext on
  Frontend frontend = Frontend::None;
  // ---- antenna switch lines of radio modules (self-built hardware) ----
  int8_t radio_rxen = -1;      // held HIGH (receive path on)
  int8_t radio_txen = -1;      // held LOW (transmit path always off)
  // ---- power (1.0.0-beta.7, board/power.cpp) ----
  Pmu pmu = Pmu::None;         // radio supply and battery readings through a PMU
  int8_t bat_ctrl = -1;        // switches the battery divider on for a reading, -1 = always on
  bool bat_ctrl_on_high = true;
  bool led_active_low = false; // board LED lights with LOW
};

#if defined(MS_BOARD_T3_V1_6)
constexpr Profile kProfile = {
    "t3_v1_6_sx1276", "LILYGO T3 V1.6/V1.6.1 (SX1276)", "SX1276",
    5, 19, 27, 18, 23,
    26, 33, 32,
    -1, -1,
    21, 22, -1,
    14, 2, 15, 13,
    25, 35, 2.0f,
    false};
#elif defined(MS_BOARD_T3_V1_3)
constexpr Profile kProfile = {
    "t3_v1_3_sx1276", "LILYGO T3 V1.3 (SX1276)", "SX1276",
    5, 19, 27, 18, 14,
    26, 33, 32,
    -1, -1,
    21, 22, -1,
    -1, -1, -1, -1,
    -1, 35, 2.0f,
    false};
#elif defined(MS_BOARD_LORA32_V1_0)
constexpr Profile kProfile = {
    "ttgo_lora32_v1_0_sx1276", "TTGO LoRa32 V1.0 (SX1276)", "SX1276",
    5, 19, 27, 18, 14,
    26, -1, -1,  // DIO1/DIO2 routing not documented for V1.0 -> FIFO polling
    -1, -1,
    4, 15, 16,
    -1, -1, -1, -1,
    2, -1, 0.0f,
    false};
#elif defined(MS_BOARD_LORA32_V2_0)
constexpr Profile kProfile = {
    "ttgo_lora32_v2_0_sx1276", "TTGO LoRa32 V2.0 (SX1276)", "SX1276",
    5, 19, 27, 18, 12,
    26, -1, -1,  // DIO1/DIO2 routing not in variant file -> FIFO polling
    -1, -1,
    21, 22, 16,
    14, 2, 15, 13,
    -1, -1, 0.0f,  // variant LED_BUILTIN=22 collides with OLED SCL -> unused
    false};
#elif defined(MS_BOARD_T3_V1_6_TCXO)
// T3 V1.6.1 TCXO version: GPIO33 switches the TCXO on (DIO1 is not wired),
// DIO2 on GPIO32. Everything else as the T3 V1.6.
constexpr Profile kProfile = {
    "t3_v1_6_tcxo_sx1276", "LILYGO T3 V1.6.1 TCXO (SX1276)", "SX1276",
    5, 19, 27, 18, 23,
    26, -1, 32,
    -1, 33,
    21, 22, -1,
    14, 2, 15, 13,
    25, 35, 2.0f,
    false};
#elif defined(MS_BOARD_HELTEC_V1)
// Heltec WiFi LoRa 32 V1 (2017): ESP32, 4 MB flash, OLED on 4/15 with reset
// 16. DIO1 is not connected on all batches (meshtastic heltec_v1) -> FIFO
// polling. No Vext switch. Battery on GPIO13 (ADC2, unusable with WLAN).
constexpr Profile kProfile = {
    "heltec_v1_sx1276", "Heltec WiFi LoRa 32 V1 (SX1276)", "SX1276",
    5, 19, 27, 18, 14,
    26, -1, 32,
    -1, -1,
    4, 15, 16,
    -1, -1, -1, -1,
    25, -1, 0.0f,
    false};
#elif defined(MS_BOARD_HELTEC_V2)
// Heltec WiFi LoRa 32 V2 / V2.1: ESP32, 8 MB flash, no SD slot (telegram log
// in the internal flash). OLED supply through Vext (GPIO21, LOW = on).
// Battery ADC differs between V2 and V2.1 and is left out.
constexpr Profile kProfile = {
    "heltec_v2_sx1276", "Heltec WiFi LoRa 32 V2 (SX1276)", "SX1276",
    5, 19, 27, 18, 14,
    26, 35, 34,
    -1, -1,
    4, 15, 16,
    -1, -1, -1, -1,
    25, -1, 0.0f,
    false,
    0, false,
    21, true};
#elif defined(MS_BOARD_HELTEC_V3)
// Heltec WiFi LoRa 32 V3 / V3.1 / V3.2: ESP32-S3FN8 (8 MB flash, no PSRAM),
// CP2102 USB-UART. Same radio and OLED wiring as the V4, but no front end:
// SX1262 with 1.8 V TCXO on DIO3, DIO2 drives the RF switch. Battery ADC
// needs ADC_CTRL (GPIO37) and is left out.
constexpr Profile kProfile = {
    "heltec_v3_sx1262", "Heltec WiFi LoRa 32 V3 (SX1262)", "SX1262",
    9, 11, 10, 8, 12,
    -1, 14, -1,
    13, -1,
    17, 18, 21,
    -1, -1, -1, -1,
    35, -1, 0.0f,
    false,
    0x02, true,
    36, true};
#elif defined(MS_BOARD_T3_S3_SX1262)
// LILYGO T3-S3 V1.x with SX1262: ESP32-S3 (4 MB flash, 2 MB PSRAM), native
// USB, SD slot on its own SPI bus. SX1262 module with 1.8 V TCXO on DIO3 and
// DIO2 as RF switch (meshtastic tlora_t3s3_v1). Battery divider 1:2 on GPIO1.
constexpr Profile kProfile = {
    "t3_s3_sx1262", "LILYGO T3-S3 V1.x (SX1262)", "SX1262",
    5, 3, 6, 7, 8,
    -1, 33, -1,
    34, -1,
    18, 17, -1,
    14, 2, 11, 13,
    37, 1, 2.0f,
    false,
    0x02, true};
#elif defined(MS_BOARD_T3_S3_SX1276)
// LILYGO T3-S3 V1.x with SX1276: as above, DIO0 9, DIO1 33, DIO2 34.
constexpr Profile kProfile = {
    "t3_s3_sx1276", "LILYGO T3-S3 V1.x (SX1276)", "SX1276",
    5, 3, 6, 7, 8,
    9, 33, 34,
    -1, -1,
    18, 17, -1,
    14, 2, 11, 13,
    37, 1, 2.0f,
    false};
#elif defined(MS_BOARD_HELTEC_V4)
// ESP32-S3R2, 2 MB PSRAM, 16 MB flash, native USB, SX1262 with 1.8 V TCXO on
// DIO3, DIO2 switches the FEM path. No SD slot. Battery divider on GPIO1,
// switched on by ADC_CTRL (GPIO37, HIGH), factor 4.9 x 1.045 (meshtastic
// heltec_v4 variant). White LED on GPIO35 (Heltec V3/V4 pin map, LED_BUILTIN
// of the V3 variant), on = HIGH.
constexpr Profile kProfile = {
    "heltec_v4_sx1262", "Heltec WiFi LoRa 32 V4 (SX1262)", "SX1262",
    9, 11, 10, 8, 12,
    -1, 14, -1,
    13, -1,
    17, 18, 21,
    -1, -1, -1, -1,
    35, 1, 4.9f * 1.045f,
    false,
    0x02, true,
    36, true,
    Frontend::HeltecV4,
    -1, -1,
    Pmu::None, 37, true};
#elif defined(MS_BOARD_TBEAM_SX1276)
// LILYGO T-Beam V1.0 / V1.1 (AXP192) and V1.2 (AXP2101): ESP32 with 4 MB flash
// and 8 MB PSRAM, no SD slot. The PMU powers the radio (AXP192 LDO2 / AXP2101
// ALDO2), the GPS (LDO3 / ALDO3) and on the AXP192 also the OLED header
// (DCDC1); PMU and the optional OLED share I2C on GPIO21/22 (0x34, 0x3C). User
// button GPIO38, LED GPIO4 (V1.1 and newer, on = LOW), PMU interrupt GPIO35
// (unused), GPS UART GPIO34/12 (unused, GPS switched off).
constexpr Profile kProfile = {
    "tbeam_sx1276", "LILYGO T-Beam V1.x (SX1276)", "SX1276",
    5, 19, 27, 18, 23,
    26, 33, 32,
    -1, -1,
    21, 22, -1,
    -1, -1, -1, -1,
    4, -1, 0.0f,
    false,
    0, false,
    -1, true,
    Frontend::None,
    -1, -1,
    Pmu::Axp, -1, true, true};
#elif defined(MS_BOARD_TBEAM_SX1262)
// LILYGO T-Beam V1.x with SX1262: as above, BUSY on GPIO32, IRQ on DIO1
// (GPIO33), 1.8 V TCXO on DIO3 and DIO2 as RF switch (meshtastic tbeam).
constexpr Profile kProfile = {
    "tbeam_sx1262", "LILYGO T-Beam V1.x (SX1262)", "SX1262",
    5, 19, 27, 18, 23,
    -1, 33, -1,
    32, -1,
    21, 22, -1,
    -1, -1, -1, -1,
    4, -1, 0.0f,
    false,
    0x02, true,
    -1, true,
    Frontend::None,
    -1, -1,
    Pmu::Axp, -1, true, true};
#elif defined(MS_BOARD_CUSTOM)
// no constant: see profile() below
#else
#error "No wMBusScope board profile selected (MS_BOARD_*)"
#endif

// The profile in use. Self-built hardware: valid after customBegin(), constant
// until the next restart.
#ifdef MS_BOARD_CUSTOM
const Profile& profile();
#else
static inline const Profile& profile() { return kProfile; }
#endif

// False only on self-built hardware before the wiring has been entered.
inline bool radioConfigured() { return profile().radio_cs >= 0; }

}  // namespace board
