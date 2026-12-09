#pragma once
// Application layer data records (EN 13757-3 DIF/VIF) of UNENCRYPTED
// telegrams. Pure C++, bounds checked, no heap. Unknown/unsupported codings
// are reported as such – nothing is guessed.
//
// Values are kept exact as integer mantissa + decimal exponent
// (value = mantissa * 10^exp10) to avoid float rounding of meter readings.

#include <stddef.h>
#include <stdint.h>

#include "wmbus_catalog.h"
#include "wmbus_header.h"

namespace wmbus {

// Values are persisted (NVS "ms_mval") as numbers: only append new entries.
enum class Quantity : uint8_t {
  Unknown = 0, Energy, Volume, Mass, Power, VolumeFlow, MassFlow, FlowTemp, ReturnTemp, TempDiff, ExtTemp,
  Pressure, Date, DateTime, Hca, OnTime, OperatingTime, FabricationNo, EnhancedId, BusAddress, Other,
  // 0.9.0: extension tables (EN 13757-3 0xFD / 0xFB) and driver values
  ErrorFlags, DigitalInput, DigitalOutput, CumulationCounter, ResetCounter, Voltage, Current, RelHumidity,
  Dimensionless, RemainingBattery, BatteryOperatingTime, ModelVersion, HardwareVersion, FirmwareVersion,
  SoftwareVersion, ParameterSet, AccessNumber, Customer, CustomerLocation, DurationTariff, DurationSinceReadout,
  StorageInterval, RfLevel, BatteryChangeDate, Temperature, Text
};
const char* toString(Quantity q);

enum class RecordFunction : uint8_t { Instantaneous = 0, Maximum = 1, Minimum = 2, DuringError = 3 };

enum class Coding : uint8_t { None = 0, Int, Bcd, Real, Ascii, Binary };

// Record flags
constexpr uint8_t kRecSynthetic = 0x01;  // created by a manufacturer specific decoder (wmbus_values)
constexpr uint8_t kRecNoPrimary = 0x02;  // never use as primary reading (e.g. partial consumption)

struct Record {
  uint8_t dif = 0;
  uint8_t vif = 0;          // primary VIF (without extension bit)
  uint8_t vif_ext_table = 0;// 0 = primary table, 0xFD / 0xFB = extension tables, 0xFF = manufacturer
  uint8_t vife_count = 0;
  uint32_t storage = 0;
  uint8_t tariff = 0;
  uint8_t subunit = 0;
  RecordFunction function = RecordFunction::Instantaneous;
  Quantity quantity = Quantity::Unknown;
  const char* unit = "";    // SI-ish unit after scaling (m³, kWh, MJ, W, °C, bar, ...)
  bool has_value = false;   // numeric value present and decoded
  int64_t mantissa = 0;
  int8_t exp10 = 0;
  bool is_date = false;     // date (type G) / date-time (type F)
  uint16_t year = 0;
  uint8_t month = 0, day = 0, hour = 0, minute = 0;
  bool date_valid = false;
  uint8_t vife0 = 0;        // first VIFE byte (0 if none)
  uint8_t data_len = 0;     // raw data bytes
  size_t offset = 0;        // offset of DIF within the APL
  size_t data_offset = 0;   // offset of the data bytes within the APL
  Coding coding = Coding::None;
  uint8_t flags = 0;        // kRec*
  const char* name = nullptr;  // value key set by a driver (static string), nullptr = generic
};

enum class DecodeResult : uint8_t {
  Ok = 0,
  Encrypted,          // security mode with encrypted blocks: key required
  NoApplicationData,
  UnsupportedFormat,  // CI / TPL not interpretable (e.g. manufacturer specific)
  Truncated,          // record runs beyond the data
  Scrambled,          // Diehl PRIOS not descrambled: values of own meters only (D61)
};
const char* toString(DecodeResult r);

// Locate the application layer (after DLL/ELL/TPL) in CRC-stripped data.
// Returns false (with reason) if the layer is encrypted or not interpretable.
bool locateApl(const uint8_t* data, size_t len, const Header& h, size_t& apl_offset, DecodeResult& why);

// Iterate over the data records. `cb` returns false to stop early.
// Returns Ok if the whole APL was parsed (or ended at manufacturer data).
typedef bool (*RecordCallback)(const Record& r, void* ctx);
DecodeResult parseRecords(const uint8_t* apl, size_t len, RecordCallback cb, void* ctx);

// Additional values beyond the primary reading, mapped onto a fixed set of
// slots with stable keys (API, MQTT, Home Assistant). Sources: standard
// EN 13757-3 records and, for QUNDIS (QDS) only, the plain-text walk-by
// block (DIF/VIF 0D FF 5F, 53 bytes, layout as documented by wmbusmeters
// driver qwaterv2). Nothing is guessed: records with VIF extensions
// (VIFE) or unknown layouts are not mapped.
enum class Extra : uint8_t {
  DueValue = 0,  // storage 1 of the primary quantity (OMS: due date value)
  DueDate,       // date of storage 1
  MonthValue,    // newest dated storage >= 2 of the primary quantity
  MonthDate,     // its date
  Volume,        // volume when the primary quantity is not volume (e.g. heat meters)
  Flow,          // volume flow (instantaneous, no VIFE)
  FlowTemp,
  ReturnTemp,
  TempDiff,
  ExtTemp,
  Power,
  ErrorDate,     // date record with function "during error"
  // 1.0.0-beta.2: battery, only what the device itself sends (D43)
  BatteryDays,     // remaining battery lifetime in days (0xFD 0x74)
  BatteryPercent,  // remaining battery in percent (Axioma: 1-byte 0xFD 0x74)
  BatteryVoltage,  // battery voltage (Ei6500 head word, voltage record of battery devices)
  Count
};
constexpr size_t kExtraCount = static_cast<size_t>(Extra::Count);
const char* key(Extra e);

struct ExtraValue {
  bool present = false;     // carried by this telegram
  bool is_date = false;
  bool date_valid = false;  // date record present but "not set" (FFFF) -> false
  int8_t exp10 = 0;
  int32_t mantissa = 0;     // value = mantissa * 10^exp10 (numbers only)
  const char* unit = "";    // static string
  uint16_t year = 0;
  uint8_t month = 0, day = 0;
  uint8_t storage = 0;
};

struct Extras {
  ExtraValue v[kExtraCount];
  bool has_status = false;  // TPL status byte (short/long TPL only)
  uint8_t status = 0;
  // Manufacturer status flags (first flag record with a known meaning, see
  // wmbus_flags.h) and battery warnings from any source but the TPL byte.
  bool has_flags = false;
  int16_t flags_rule = -1;  // wmbus_flags rule index
  uint32_t flags = 0;
  bool battery_known = false;  // device reports a battery warning bit we can read
  bool battery_low = false;    // ... and it is set
};

// Convenience: decode the primary reading (first instantaneous, storage 0,
// tariff 0, subunit 0 record with volume, energy or HCA quantity), the
// meter date/time and the additional values (see Extras). For QUNDIS
// walk-by telegrams (CI 0x78, no standard volume record) the primary value
// is taken from the plain-text walk-by block.
struct Reading {
  DecodeResult result = DecodeResult::NoApplicationData;
  bool has_value = false;
  Record value;
  bool has_datetime = false;
  Record datetime;
  uint8_t records = 0;
  bool value_from_walk_by = false;  // primary value taken from the QDS walk-by block
  bool walk_by_encrypted = false;   // QDS walk-by block present but AES encrypted
  Driver driver = Driver::None;     // decoder used (wmbus_values.h selectDriver)
  Extras extras;
};

// QUNDIS walk-by block (content of the 0D FF 5F record, 53 bytes). Byte 9
// is the VIF of the readings: 0x13 volume (litres, Q water), 0x05/0x06/0x0D/
// 0x0E energy (Q heat), 0x6E heat cost allocation units (Q caloric).
struct QdsWalkBy {
  bool valid = false;      // plain-text layout recognised
  bool encrypted = false;  // header byte 4 == 0x35
  Quantity quantity = Quantity::Unknown;
  const char* unit = "";
  int8_t exp10 = 0;        // value = total * 10^exp10 unit
  bool has_total = false;
  int32_t total = 0;
  bool has_due = false, has_month = false;
  int32_t due = 0, month = 0;
  Record error_date, due_date, month_date;  // quantity Date, date_valid as decoded
};
bool decodeQdsWalkBy(const uint8_t* b, size_t n, QdsWalkBy& out);
Reading decodeReading(const uint8_t* data, size_t len, const Header& h);

// True for quantities whose binary data are bit fields / identifiers
// (read unsigned, shown as hex or digits, never as a measurement).
bool isIdentifierQuantity(Quantity q);

// Format mantissa * 10^exp10 as decimal text (no float), e.g. 174,-3 -> "0.174".
void formatDecimal(int64_t mantissa, int8_t exp10, char* out, size_t cap);

}  // namespace wmbus
