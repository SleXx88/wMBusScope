#pragma once
// Radio and SD card wiring of self-built hardware (PLAN_EIGENBAU): validation
// and the trial/rollback state machine. Pure C++ (no Arduino), unit tested.
//
// A new wiring is stored as candidate and used at the next boot. It becomes
// active once the chip answered, the wiring test passed and the device ran
// stable for a while. A crash or a failed test keeps the previous wiring.

#include <stddef.h>
#include <stdint.h>

namespace hwcfg {

enum class Chip : uint8_t { None = 0, Sx1276 = 1, Sx1262 = 2, Cc1101 = 3 };  // stored in NVS
const char* toString(Chip c);             // "none", "SX1276", "SX1262", "CC1101"
bool parseChip(const char* s, Chip& out);  // case-insensitive, without "none"

// All pins are GPIO numbers, -1 = not connected. Stored in NVS: only append
// fields and raise Store::kVersion.
struct RadioConfig {
  Chip chip = Chip::None;
  int8_t sck = -1, miso = -1, mosi = -1, cs = -1;
  int8_t rst = -1;      // not on the CC1101 (reset over SPI)
  int8_t irq = -1;      // SX1276 and SX1262: DIO1, CC1101: GDO0 or GDO2
  int8_t busy = -1;     // SX1262 only
  int8_t tcxo_en = -1;  // SX1276 only: supply of an external TCXO, HIGH = on
  uint8_t tcxo_code = 0;  // SX1262 only: DIO3 voltage code (1..7), 0 = crystal
  uint8_t dio2_rf_switch = 1;  // SX1262 only: DIO2 drives the antenna switch
  int8_t rxen = -1, txen = -1;  // antenna switch lines: RXEN held HIGH, TXEN held LOW
};

// SX126x SetDIO3AsTcxoCtrl codes as tenths of a volt (17, 18, 22, 24, 27, 30,
// 33). 0 = crystal. 1.6 V has code 0 and cannot be told apart from "none".
bool tcxoCodeFromDecivolt(int dv, uint8_t& code);
int tcxoDecivolt(uint8_t code);

// Pin check supplied by the caller: text why the pin cannot be used or nullptr.
using PinCheck = const char* (*)(int pin, bool need_output, void* ctx);

struct Problem {
  const char* field = nullptr;  // nullptr = valid
  int8_t pin = -1;
  const char* text = nullptr;
  bool ok() const { return field == nullptr; }
};
Problem validate(const RadioConfig& c, PinCheck check, void* ctx);

// Calls fn for every pin of the configuration that is used by its chip.
using PinFn = void (*)(const char* field, int8_t pin, bool output, void* ctx);
void forEachPin(const RadioConfig& c, PinFn fn, void* ctx);
bool usesPin(const RadioConfig& c, int pin);
// Reset the fields that the selected chip does not have to their defaults.
void clearUnused(RadioConfig& c);

// ---- SD card ----------------------------------------------------------------
// SPI bus of its own, all four pins or none. Without a trial: a card that does
// not answer is reported by the storage module and disturbs nothing else.
struct SdConfig {  // stored in NVS
  int8_t sck = -1, miso = -1, mosi = -1, cs = -1;
  bool connected() const { return sck >= 0 || miso >= 0 || mosi >= 0 || cs >= 0; }
};
Problem validate(const SdConfig& c, PinCheck check, void* ctx);
bool usesPin(const SdConfig& c, int pin);

// ---- trial ------------------------------------------------------------------
enum class Phase : uint8_t { None = 0, Pending = 1, Trying = 2, Failed = 3 };
enum class Reason : uint8_t {
  None = 0,
  NoResponse,     // nothing plausible on SPI
  WrongChip,      // another transceiver answers (Trial::found)
  ReadbackFailed, // chip answers, but written registers do not read back
  ResetNoEffect,
  BusyNoSignal,
  IrqNoSignal,
  ChipSetup,      // receiver setup failed (SX1262: usually the clock/TCXO setting)
  Crashed,        // crash or brownout while the candidate was in use
  Interrupted,    // restarted too often before the candidate was confirmed
};
const char* toString(Phase p);
const char* toString(Reason r);

// Transceivers the identification can name.
enum class Found : uint8_t { Unknown = 0, Sx127x, Sx126x, Cc1101 };
const char* toString(Found f);

struct Trial {
  Phase phase = Phase::None;
  uint8_t attempts = 0;
  Reason reason = Reason::None;
  Found found = Found::Unknown;
};
constexpr uint8_t kMaxAttempts = 3;

struct Store {
  static constexpr uint8_t kVersion = 1;
  uint8_t version = kVersion;
  RadioConfig active;
  RadioConfig candidate;
  Trial trial;
};

// Start of a boot: decides which configuration is used. Returns true if the
// candidate is used now. `changed` is set if the store must be written before
// any pin is driven.
bool bootStep(Store& s, bool last_reset_was_crash, bool& changed);
void propose(Store& s, const RadioConfig& c);
void fail(Store& s, Reason r, Found f = Found::Unknown);
void commit(Store& s);  // candidate becomes active
bool discard(Store& s);  // forget a failed candidate, false if there is none

}  // namespace hwcfg
