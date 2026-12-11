#include "system_info.h"
#include "fw_version.h"

#include <stdio.h>
#include <string.h>

#include "board/frontend.h"
#include "board/power.h"

#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>

#include "board_profile.h"
#include "storage/sd_log.h"


namespace core {

static char g_boot_id[17] = {0};

void initBootId() {
  const uint32_t a = esp_random();
  const uint32_t b = esp_random();
  snprintf(g_boot_id, sizeof(g_boot_id), "%08lx%08lx", static_cast<unsigned long>(a), static_cast<unsigned long>(b));
}

const char* bootId() { return g_boot_id; }

const char* resetReasonString() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt_watchdog";
    case ESP_RST_TASK_WDT: return "task_watchdog";
    case ESP_RST_WDT: return "other_watchdog";
    case ESP_RST_DEEPSLEEP: return "deep_sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
  }
}

void fillSystem(JsonObject o) {
  esp_chip_info_t ci;
  esp_chip_info(&ci);
  o["firmware"] = MS_FW_VERSION;
  o["build"] = __DATE__ " " __TIME__;
  o["idf"] = esp_get_idf_version();
  char ard[16];  // 0.9.19: Arduino core version for the info page
  snprintf(ard, sizeof(ard), "%d.%d.%d", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR,
           ESP_ARDUINO_VERSION_PATCH);
  o["arduino"] = ard;
  o["board_profile"] = board::profile().id;
  o["board_name"] = board::profile().name;
  o["boot_id"] = g_boot_id;
  o["uptime_ms"] = static_cast<uint64_t>(esp_timer_get_time() / 1000);
  o["reset_reason"] = resetReasonString();
  JsonObject mcu = o["mcu"].to<JsonObject>();
  mcu["model"] = ESP.getChipModel();
  mcu["revision"] = ESP.getChipRevision();
  mcu["cores"] = ci.cores;
  mcu["cpu_mhz"] = ESP.getCpuFreqMHz();
  mcu["features"]["wifi"] = (ci.features & CHIP_FEATURE_WIFI_BGN) != 0;
  mcu["features"]["bt"] = (ci.features & CHIP_FEATURE_BT) != 0;
  mcu["features"]["ble"] = (ci.features & CHIP_FEATURE_BLE) != 0;
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char macs[18];
  snprintf(macs, sizeof(macs), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  mcu["mac_sta"] = macs;
  JsonObject mem = o["memory"].to<JsonObject>();
  mem["flash_size"] = ESP.getFlashChipSize();
  mem["flash_speed_hz"] = ESP.getFlashChipSpeed();
  mem["psram_size"] = ESP.getPsramSize();
  mem["heap_free"] = ESP.getFreeHeap();
  mem["heap_min_free"] = ESP.getMinFreeHeap();
  mem["heap_max_alloc"] = ESP.getMaxAllocHeap();
  // Byte-addressable memory only (the IRAM heap region is 32-bit access only
  // and cannot hold byte buffers such as TLS records).
  mem["heap_8bit_free"] = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  mem["heap_8bit_max_block"] = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  mem["heap_8bit_min_free"] = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  // Both run esp_image_verify() over the whole image (SHA-256 of ~1.8 MB,
  // 300 ms each on a classic ESP32): once per boot is enough (2026-12-11).
  static uint32_t sketch_size = 0, sketch_free = 0;
  if (!sketch_size) {
    sketch_free = ESP.getFreeSketchSpace();
    sketch_size = ESP.getSketchSize();
  }
  mem["sketch_size"] = sketch_size;
  mem["sketch_free"] = sketch_free;
}

void captureInventory(HwInventory& inv) {
  esp_chip_info_t ci;
  esp_chip_info(&ci);
  inv.chip_model = ESP.getChipModel();  // static string
  inv.chip_revision = ci.revision;
  inv.cores = ci.cores;
  inv.cpu_mhz = ESP.getCpuFreqMHz();
  inv.flash_size = ESP.getFlashChipSize();
  inv.psram_size = ESP.getPsramSize();
}

void captureInventoryHeap(HwInventory& inv) {
  if (inv.heap_captured) return;
  inv.heap8_free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  inv.heap8_block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  inv.heap_captured_at_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
  inv.heap_captured = true;
}

void fillInventory(JsonObject o, const HwInventory& inv) {
  o["chip_model"] = inv.chip_model;
  o["chip_revision"] = inv.chip_revision;
  o["cores"] = inv.cores;
  o["cpu_mhz"] = inv.cpu_mhz;
  o["flash_size"] = inv.flash_size;
  o["psram_size"] = inv.psram_size;
  if (inv.heap_captured) {
    o["heap_8bit_free_after_start"] = inv.heap8_free;
    o["heap_8bit_max_block_after_start"] = inv.heap8_block;
    o["heap_captured_at_ms"] = inv.heap_captured_at_ms;
  } else {
    o["heap_8bit_free_after_start"] = nullptr;  // not yet taken (first 30 s)
    o["heap_8bit_max_block_after_start"] = nullptr;
    o["heap_captured_at_ms"] = nullptr;
  }
}

void fillHardware(JsonObject o, const HwDiag& d) {
  const auto& p = board::profile();
  JsonObject r = o["radio"].to<JsonObject>();
  r["expected_family"] = p.radio_family;
  if (!d.radio_probed) {
    r["status"] = board::radioConfigured() ? "not_checked" : "not_configured";
  } else {
    r["spi_ok"] = d.radio.spi_ok;
    const bool sx127x = !strcmp(p.radio_family, "SX1276");
    const bool cc1101 = !strcmp(p.radio_family, "CC1101");
    if (sx127x || cc1101) {
      char v[5];
      snprintf(v, sizeof(v), "0x%02X", d.radio.version);
      r["reg_version"] = v;
    } else {
      r["ident"] = static_cast<const char*>(d.radio.ident);  // SX126x version string (register 0x0320)
    }
    r["family_detected"] = d.radio.family;
    r["write_readback_ok"] = d.radio.write_readback_ok;
    r["status"] = (d.radio.family_ok && d.radio.write_readback_ok) ? "ok" : (d.radio.spi_ok ? "unexpected_chip" : "no_response");
    r["note"] = sx127x ? "RegVersion cannot distinguish SX1276 (868) from SX1278 (433); check board marking/RF matching"
                : cc1101 ? "the chip cannot tell an 868 MHz module from a 433 MHz one; check the module marking"
                         : "SX1261 and SX1262 report the same identification; the 868 MHz matching comes from the board";
  }
  JsonObject pins = r["pins"].to<JsonObject>();
  pins["sck"] = p.radio_sck; pins["miso"] = p.radio_miso; pins["mosi"] = p.radio_mosi;
  pins["cs"] = p.radio_cs; pins["rst"] = p.radio_rst;
  pins["dio0"] = p.radio_dio0; pins["dio1"] = p.radio_dio1; pins["dio2"] = p.radio_dio2;
  if (p.radio_busy >= 0) pins["busy"] = p.radio_busy;
  const board::FrontendState& fe = board::frontend();
  JsonObject fo = r["frontend"].to<JsonObject>();
  fo["type"] = fe.type;
  fo["rx_lna"] = fe.lna;
  fo["detected_by"] = fe.source;

  JsonObject ol = o["oled"].to<JsonObject>();
  if (!d.oled_probed) {
    ol["status"] = "not_checked";
  } else {
    ol["status"] = d.oled_present ? "ok" : "not_found";
    if (d.oled_present) ol["i2c_addr"] = d.oled_addr;
  }
  ol["sda"] = p.i2c_sda; ol["scl"] = p.i2c_scl;

  JsonObject sd = o["sd"].to<JsonObject>();
  sd["present_in_profile"] = p.sd_cs >= 0;
  sd["status"] = storage::stateString();
  sd["log_medium"] = storage::medium();
  sd["shares_radio_spi"] = p.sd_shares_radio_spi;

  JsonObject psr = o["psram"].to<JsonObject>();
  psr["status"] = ESP.getPsramSize() > 0 ? "ok" : "absent";

  JsonObject wifi = o["wifi"].to<JsonObject>();
  wifi["status"] = "not_started";

  JsonObject bat = o["battery"].to<JsonObject>();
  bat["adc_pin"] = p.bat_adc;
  bat["source"] = power::toString(power::source());
  // available: PMU or ADC reading; pmu_not_found: profile has a PMU that did not answer
  bat["status"] = power::available() ? "available" : p.pmu != board::Pmu::None ? "pmu_not_found" : "not_available";
  if (p.pmu != board::Pmu::None) {
    char id[5];
    snprintf(id, sizeof(id), "0x%02X", power::pmuChipId());
    bat["pmu_chip_id"] = id;
  }
}

}  // namespace core
