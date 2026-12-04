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
//
// A pin value of -1 means "not present / not connected in this profile".
// No GPIO in this file is driven as an output except the documented radio
// RESET / CS lines, the OLED reset line, the Vext power switch, the RF
// front-end control pins (board/frontend.cpp) and the status LED
// (board/status_led.cpp) where a profile names them.

#include <stdint.h>

namespace board {

// RF front end between radio and antenna that needs GPIO control for RX.
enum class Frontend : uint8_t {
  None,      // direct antenna path (or switch driven by the radio itself)
  HeltecV4,  // GC1109 (V4.2) or KCT8103L (V4.3), detected at boot, see board/frontend.cpp
};

struct Profile {
  const char* id;            // stable profile id (== PlatformIO env name)
  const char* name;          // human readable
  const char* radio_family;  // "SX1276" / "SX1262"
  // Radio SPI
  int8_t radio_sck, radio_miso, radio_mosi, radio_cs, radio_rst;
  int8_t radio_dio0, radio_dio1, radio_dio2;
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
#elif defined(MS_BOARD_HELTEC_V4)
// ESP32-S3R2, 2 MB PSRAM, 16 MB flash, native USB, SX1262 with 1.8 V TCXO on
// DIO3, DIO2 switches the FEM path. No SD slot. Battery ADC (GPIO1) needs
// ADC_CTRL (GPIO37) and is left out until it is measured. White LED on GPIO35
// (Heltec V3/V4 pin map, LED_BUILTIN of the V3 variant), on = HIGH.
constexpr Profile kProfile = {
    "heltec_v4_sx1262", "Heltec WiFi LoRa 32 V4 (SX1262)", "SX1262",
    9, 11, 10, 8, 12,
    -1, 14, -1,
    13, -1,
    17, 18, 21,
    -1, -1, -1, -1,
    35, -1, 0.0f,
    false,
    0x02, true,
    36, true,
    Frontend::HeltecV4};
#else
#error "No wMBusScope board profile selected (MS_BOARD_*)"
#endif

}  // namespace board
