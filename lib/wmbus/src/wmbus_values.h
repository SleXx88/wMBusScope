#pragma once
// Decoder selection, manufacturer specific decoders and the generic list of
// named values of one telegram.
//
// Manufacturer specific payloads are converted into ordinary Records
// (flag kRecSynthetic) so that the primary reading, the additional values
// (Extras), MQTT/Home Assistant and the value list all use the same path.
// Layouts and field meanings of the manufacturer specific formats follow
// the public documentation in wmbusmeters (see docs/dev/DECISIONS.md D21); they
// were re-implemented and are checked against the published test telegrams
// (test/test_catalog). Nothing is decoded that is not documented there.
//
// No heap, no floats in the value path, bounds checked.

#include <stddef.h>
#include <stdint.h>

#include "wmbus_catalog.h"
#include "wmbus_header.h"
#include "wmbus_records.h"

namespace wmbus {

// Cheap selection from the header (and the first payload byte for Techem):
// no catalog search, safe for the processor task.
Driver selectDriver(const Header& h, const uint8_t* data, size_t len);

// Expand a manufacturer specific application layer (CI 0xA0..0xB7) into
// records. `payload` starts after the CI byte. Returns false if the driver
// does not know this layout (nothing is emitted then).
bool expandMfct(Driver d, const uint8_t* payload, size_t n, const Header& h, RecordCallback cb, void* ctx);

// Records of a decoded QUNDIS walk-by block (total, due values, monthly
// differences).
void expandQdsWalkBy(const QdsWalkBy& w, const uint8_t* block, RecordCallback cb, void* ctx);

enum class ValueKind : uint8_t { Number = 0, Date, DateTime, Text, Flags };
const char* toString(ValueKind k);

struct Value {
  char key[40];               // stable machine key, e.g. "volume", "volume_s1", "alarm_counter"
  Quantity quantity = Quantity::Unknown;
  const char* unit = "";
  ValueKind kind = ValueKind::Number;
  int64_t mantissa = 0;       // Number: value = mantissa * 10^exp10
  int8_t exp10 = 0;
  bool valid = true;          // false: field present but "not set" (e.g. date FFFF)
  uint16_t year = 0;
  uint8_t month = 0, day = 0, hour = 0, minute = 0;
  char text[64];              // Text / Flags (flag names separated by blanks, "OK" if none)
  uint32_t storage = 0;
  uint8_t tariff = 0, subunit = 0;
  RecordFunction function = RecordFunction::Instantaneous;
  bool synthetic = false;     // derived by a manufacturer specific decoder
  uint8_t dif = 0, vif = 0, vif_ext = 0, vife_count = 0, vife0 = 0;
};
typedef bool (*ValueCallback)(const Value& v, void* ctx);

struct ValueResult {
  DecodeResult result = DecodeResult::NoApplicationData;
  Driver driver = Driver::None;
  uint16_t count = 0;
};

// All values of a CRC-stripped (and, if applicable, decrypted) telegram.
// Includes the TPL status byte as "tpl_status" (flags). `cb` returns false
// to stop.
ValueResult forEachValue(const uint8_t* data, size_t len, const Header& h, ValueCallback cb, void* ctx);

}  // namespace wmbus
