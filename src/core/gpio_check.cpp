#include "gpio_check.h"

#include <Arduino.h>
#include <sdkconfig.h>
#include <string.h>

#include "board_profile.h"

namespace core {
namespace {

#if !CONFIG_IDF_TARGET_ESP32S3
bool isPico() { return strstr(ESP.getChipModel(), "PICO") != nullptr; }
#endif

// Pins the board profile uses for fixed functions.
const char* boardUse(int pin) {
  const auto& p = board::kProfile;
  const int8_t radio[] = {p.radio_sck, p.radio_miso, p.radio_mosi, p.radio_cs, p.radio_rst,
                          p.radio_dio0, p.radio_dio1, p.radio_dio2, p.radio_busy, p.radio_tcxo_en};
  for (int8_t r : radio)
    if (r == pin) return "vom Funkchip belegt";
  const int8_t sd[] = {p.sd_sck, p.sd_miso, p.sd_mosi, p.sd_cs};
  for (int8_t r : sd)
    if (r == pin) return "für die SD-Karte des Boards reserviert";
  if (p.bat_adc == pin) return "für die Akkumessung reserviert";
  if (p.vext == pin) return "schaltet die Versorgung von Display und Peripherie (Vext)";
  if (p.frontend == board::Frontend::HeltecV4 && (pin == 2 || pin == 5 || pin == 7 || pin == 46))
    return "steuert den HF-Verstärker (FEM) vor der Antenne";
  return nullptr;
}

}  // namespace

#if CONFIG_IDF_TARGET_ESP32S3
int gpioMax() { return 48; }

const char* gpioProblem(int pin, bool need_output) {
  (void)need_output;  // every ESP32-S3 GPIO can drive
  if (pin < 0) return nullptr;
  if (pin > 48 || (pin >= 22 && pin <= 25)) return "GPIO existiert auf dem ESP32-S3 nicht";
  if (pin >= 26 && pin <= 32) return "GPIO 26–32 sind mit Flash und PSRAM verbunden";
#if CONFIG_SPIRAM_MODE_OCT || CONFIG_ESPTOOLPY_OCT_FLASH
  if (pin >= 33 && pin <= 37) return "GPIO 33–37 gehören bei diesem Modul zum Octal-Flash/-PSRAM";
#endif
  if (pin == 19 || pin == 20) return "USB-Anschluss (D−/D+) – für Diagnose und Wiederherstellung belegt";
  if (pin == 43 || pin == 44) return "UART0 (TX/RX) – für Diagnose belegt";
  return boardUse(pin);
}

const char* gpioWarning(int pin) {
  if (pin == 0) return "Strapping-Pin (BOOT): beim Einschalten nicht auf LOW ziehen";
  if (pin == 3 || pin == 45 || pin == 46) return "Strapping-Pin: beim Start nicht extern beschalten";
  if (pin >= 0 && pin == board::kProfile.led) return "Board-LED hängt an diesem Pin";
  return nullptr;
}

bool gpioHasPull(int pin) { return pin >= 0 && pin <= 48; }

#else  // classic ESP32
int gpioMax() { return 39; }

const char* gpioProblem(int pin, bool need_output) {
  if (pin < 0) return nullptr;
  if (pin >= 6 && pin <= 11) return "GPIO 6–11 sind mit dem Flash verbunden";
  const bool exists = (pin <= 5) || (pin >= 12 && pin <= 19) || (pin >= 21 && pin <= 23) ||
                      (pin >= 25 && pin <= 27) || (pin >= 32 && pin <= 39);
  if (!exists) return "GPIO existiert auf dem ESP32 nicht";
  if (isPico() && (pin == 16 || pin == 17)) return "GPIO 16/17 sind beim ESP32-PICO intern belegt";
  if (pin == 1 || pin == 3) return "USB-Seriell (UART0) – für Diagnose und Wiederherstellung belegt";
  if (pin == 12) return "GPIO 12 bestimmt beim Start die Flash-Spannung (Strapping) und wird nicht verwendet";
  if (need_output && pin >= 34) return "GPIO 34–39 sind nur Eingänge";
  return boardUse(pin);
}

const char* gpioWarning(int pin) {
  if (pin == 0) return "Strapping-Pin (BOOT): beim Einschalten nicht auf LOW ziehen";
  if (pin == 2 || pin == 5 || pin == 15) return "Strapping-Pin: beim Start nicht extern beschalten";
  if (pin >= 34 && pin <= 39) return "kein interner Pull-Widerstand: externen Widerstand verwenden";
  if (pin >= 0 && pin == board::kProfile.led) return "Board-LED hängt an diesem Pin";
  return nullptr;
}

bool gpioHasPull(int pin) { return pin >= 0 && pin < 34; }
#endif

}  // namespace core
