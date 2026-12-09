#include "wmbus_records.h"

#include "wmbus_flags.h"
#include "wmbus_values.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace wmbus {

const char* toString(Quantity q) {
  switch (q) {
    case Quantity::Energy: return "energy";
    case Quantity::Volume: return "volume";
    case Quantity::Mass: return "mass";
    case Quantity::Power: return "power";
    case Quantity::VolumeFlow: return "volume_flow";
    case Quantity::MassFlow: return "mass_flow";
    case Quantity::FlowTemp: return "flow_temperature";
    case Quantity::ReturnTemp: return "return_temperature";
    case Quantity::TempDiff: return "temperature_difference";
    case Quantity::ExtTemp: return "external_temperature";
    case Quantity::Pressure: return "pressure";
    case Quantity::Date: return "date";
    case Quantity::DateTime: return "datetime";
    case Quantity::Hca: return "hca_units";
    case Quantity::OnTime: return "on_time";
    case Quantity::OperatingTime: return "operating_time";
    case Quantity::FabricationNo: return "fabrication_no";
    case Quantity::EnhancedId: return "enhanced_id";
    case Quantity::BusAddress: return "bus_address";
    case Quantity::Other: return "other";
    case Quantity::ErrorFlags: return "error_flags";
    case Quantity::DigitalInput: return "digital_input";
    case Quantity::DigitalOutput: return "digital_output";
    case Quantity::CumulationCounter: return "cumulation_counter";
    case Quantity::ResetCounter: return "reset_counter";
    case Quantity::Voltage: return "voltage";
    case Quantity::Current: return "current";
    case Quantity::RelHumidity: return "relative_humidity";
    case Quantity::Dimensionless: return "dimensionless";
    case Quantity::RemainingBattery: return "remaining_battery_life";
    case Quantity::BatteryOperatingTime: return "battery_operating_time";
    case Quantity::ModelVersion: return "model_version";
    case Quantity::HardwareVersion: return "hardware_version";
    case Quantity::FirmwareVersion: return "firmware_version";
    case Quantity::SoftwareVersion: return "software_version";
    case Quantity::ParameterSet: return "parameter_set";
    case Quantity::AccessNumber: return "access_number";
    case Quantity::Customer: return "customer";
    case Quantity::CustomerLocation: return "customer_location";
    case Quantity::DurationTariff: return "duration_of_tariff";
    case Quantity::DurationSinceReadout: return "duration_since_readout";
    case Quantity::StorageInterval: return "storage_interval";
    case Quantity::RfLevel: return "rf_level";
    case Quantity::BatteryChangeDate: return "battery_change_date";
    case Quantity::Temperature: return "temperature";
    case Quantity::Text: return "text";
    default: return "unknown";
  }
}

const char* toString(DecodeResult r) {
  switch (r) {
    case DecodeResult::Ok: return "ok";
    case DecodeResult::Encrypted: return "key_required";
    case DecodeResult::NoApplicationData: return "no_data";
    case DecodeResult::UnsupportedFormat: return "unsupported_format";
    case DecodeResult::Truncated: return "truncated";
    case DecodeResult::Scrambled: return "own_meter_only";
  }
  return "unknown";
}

bool locateApl(const uint8_t* d, size_t len, const Header& h, size_t& apl, DecodeResult& why) {
  why = DecodeResult::UnsupportedFormat;
  if (!h.valid || !h.has_ci || len < 11) {
    why = DecodeResult::NoApplicationData;
    return false;
  }
  if (h.has_ell && h.ell_encrypted) {
    why = DecodeResult::Encrypted;
    return false;
  }
  if (!h.has_tpl_ci) {
    why = DecodeResult::NoApplicationData;
    return false;
  }
  const size_t pos = h.tpl_offset;
  if (pos >= len || d[pos] != h.tpl_ci) return false;
  switch (h.tpl) {
    case TplType::None: apl = pos + 1; break;
    case TplType::Short: apl = pos + 5; break;
    case TplType::Long: apl = pos + 13; break;
    case TplType::Mfct: apl = pos + 1; break;  // proprietary layout, see wmbus_drivers
    default: return false;                     // unknown CI
  }
  if (h.tpl == TplType::Short || h.tpl == TplType::Long) {
    if (h.security_mode < 0) return false;
    if (h.security_mode != 0 && h.encrypted_blocks != 0 && !h.decrypted) {
      why = DecodeResult::Encrypted;
      return false;
    }
  }
  if (apl >= len) {
    why = DecodeResult::NoApplicationData;
    return false;
  }
  why = DecodeResult::Ok;
  return true;
}

namespace {

int64_t readInt(const uint8_t* p, size_t n) {
  uint64_t v = 0;
  for (size_t i = 0; i < n; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
  if (n < 8 && (p[n - 1] & 0x80)) v |= ~0ULL << (8 * n);  // sign extend
  return static_cast<int64_t>(v);
}

// BCD little endian; a high nibble 0xF in the most significant byte means
// negative (EN 13757-3). Returns false on a non-decimal digit.
bool readBcd(const uint8_t* p, size_t n, int64_t& out) {
  int64_t v = 0;
  bool neg = false;
  for (size_t i = n; i-- > 0;) {
    uint8_t hi = p[i] >> 4, lo = p[i] & 0x0F;
    if (i == n - 1 && hi == 0x0F) {
      neg = true;
      hi = 0;
    }
    if (hi > 9 || lo > 9) return false;
    v = v * 100 + hi * 10 + lo;
  }
  out = neg ? -v : v;
  return true;
}

// EN 13757-3 table 14 (VIF extension 0xFD).
void classifyFD(Record& r) {
  const uint8_t c = r.vif;
  static const char* const kTime4[] = {"s", "min", "h", "d"};
  r.quantity = Quantity::Other;
  if (c == 0x08) r.quantity = Quantity::AccessNumber;
  else if (c == 0x0B) r.quantity = Quantity::ParameterSet;
  else if (c == 0x0C) r.quantity = Quantity::ModelVersion;
  else if (c == 0x0D) r.quantity = Quantity::HardwareVersion;
  else if (c == 0x0E) r.quantity = Quantity::FirmwareVersion;
  else if (c == 0x0F) r.quantity = Quantity::SoftwareVersion;
  else if (c == 0x10) r.quantity = Quantity::CustomerLocation;
  else if (c == 0x11) r.quantity = Quantity::Customer;
  else if (c == 0x17) r.quantity = Quantity::ErrorFlags;
  else if (c == 0x1A) r.quantity = Quantity::DigitalOutput;
  else if (c == 0x1B) r.quantity = Quantity::DigitalInput;
  else if (c >= 0x24 && c <= 0x27) { r.quantity = Quantity::StorageInterval; r.unit = kTime4[c & 3]; }
  else if (c == 0x28) { r.quantity = Quantity::StorageInterval; r.unit = "month"; }
  else if (c == 0x29) { r.quantity = Quantity::StorageInterval; r.unit = "a"; }
  else if (c >= 0x2C && c <= 0x2F) { r.quantity = Quantity::DurationSinceReadout; r.unit = kTime4[c & 3]; }
  else if (c >= 0x31 && c <= 0x33) { r.quantity = Quantity::DurationTariff; r.unit = kTime4[c & 3]; }
  else if (c == 0x3A) r.quantity = Quantity::Dimensionless;
  else if (c >= 0x40 && c <= 0x4F) { r.quantity = Quantity::Voltage; r.unit = "V"; r.exp10 = static_cast<int8_t>((c & 0x0F) - 9); }
  else if (c >= 0x50 && c <= 0x5F) { r.quantity = Quantity::Current; r.unit = "A"; r.exp10 = static_cast<int8_t>((c & 0x0F) - 12); }
  else if (c == 0x60) r.quantity = Quantity::ResetCounter;
  else if (c == 0x61) r.quantity = Quantity::CumulationCounter;
  else if (c >= 0x6C && c <= 0x6F) {
    static const char* const u[] = {"h", "d", "month", "a"};
    r.quantity = Quantity::BatteryOperatingTime;
    r.unit = u[c & 3];
  }
  else if (c == 0x70) r.quantity = Quantity::BatteryChangeDate;
  else if (c == 0x71) { r.quantity = Quantity::RfLevel; r.unit = "dBm"; }
  else if (c == 0x74) { r.quantity = Quantity::RemainingBattery; r.unit = "d"; }
}

// EN 13757-3 table 13 (VIF extension 0xFB), only the SI entries.
void classifyFB(Record& r) {
  const uint8_t c = r.vif;
  const int n = c & 0x01;
  r.quantity = Quantity::Other;
  if (c <= 0x01) { r.quantity = Quantity::Energy; r.unit = "kWh"; r.exp10 = static_cast<int8_t>(n - 1 + 3); }
  else if (c >= 0x08 && c <= 0x09) { r.quantity = Quantity::Energy; r.unit = "MJ"; r.exp10 = static_cast<int8_t>(n - 1 + 3); }
  else if (c >= 0x10 && c <= 0x11) { r.quantity = Quantity::Volume; r.unit = "m³"; r.exp10 = static_cast<int8_t>(n + 2); }
  else if (c >= 0x18 && c <= 0x19) { r.quantity = Quantity::Mass; r.unit = "kg"; r.exp10 = static_cast<int8_t>(n + 2 + 3); }
  else if (c >= 0x1A && c <= 0x1B) { r.quantity = Quantity::RelHumidity; r.unit = "%"; r.exp10 = static_cast<int8_t>(n - 1); }
  else if (c >= 0x28 && c <= 0x29) { r.quantity = Quantity::Power; r.unit = "kW"; r.exp10 = static_cast<int8_t>(n - 1 + 3); }
}

void classify(Record& r) {
  const uint8_t c = r.vif;
  const int n = c & 0x07;
  r.exp10 = 0;
  if (r.vif_ext_table == 0xFD) {
    classifyFD(r);
    return;
  }
  if (r.vif_ext_table == 0xFB) {
    classifyFB(r);
    return;
  }
  if (r.vif_ext_table != 0) {
    r.quantity = Quantity::Other;
    return;
  }
  if (c <= 0x07) { r.quantity = Quantity::Energy; r.unit = "kWh"; r.exp10 = static_cast<int8_t>(n - 3 - 3); }
  else if (c <= 0x0F) { r.quantity = Quantity::Energy; r.unit = "MJ"; r.exp10 = static_cast<int8_t>(n - 6); }
  else if (c <= 0x17) { r.quantity = Quantity::Volume; r.unit = "m³"; r.exp10 = static_cast<int8_t>(n - 6); }
  else if (c <= 0x1F) { r.quantity = Quantity::Mass; r.unit = "kg"; r.exp10 = static_cast<int8_t>(n - 3); }
  else if (c <= 0x27) {
    static const char* const u[] = {"s", "min", "h", "d"};
    r.quantity = c <= 0x23 ? Quantity::OnTime : Quantity::OperatingTime;
    r.unit = u[c & 0x03];
  }
  else if (c <= 0x2F) { r.quantity = Quantity::Power; r.unit = "kW"; r.exp10 = static_cast<int8_t>(n - 3 - 3); }
  else if (c <= 0x37) { r.quantity = Quantity::Power; r.unit = "J/h"; r.exp10 = static_cast<int8_t>(n); }
  else if (c <= 0x3F) { r.quantity = Quantity::VolumeFlow; r.unit = "m³/h"; r.exp10 = static_cast<int8_t>(n - 6); }
  else if (c <= 0x47) { r.quantity = Quantity::VolumeFlow; r.unit = "m³/min"; r.exp10 = static_cast<int8_t>(n - 7); }
  else if (c <= 0x4F) { r.quantity = Quantity::VolumeFlow; r.unit = "m³/s"; r.exp10 = static_cast<int8_t>(n - 9); }
  else if (c <= 0x57) { r.quantity = Quantity::MassFlow; r.unit = "kg/h"; r.exp10 = static_cast<int8_t>(n - 3); }
  else if (c <= 0x5B) { r.quantity = Quantity::FlowTemp; r.unit = "°C"; r.exp10 = static_cast<int8_t>((c & 3) - 3); }
  else if (c <= 0x5F) { r.quantity = Quantity::ReturnTemp; r.unit = "°C"; r.exp10 = static_cast<int8_t>((c & 3) - 3); }
  else if (c <= 0x63) { r.quantity = Quantity::TempDiff; r.unit = "K"; r.exp10 = static_cast<int8_t>((c & 3) - 3); }
  else if (c <= 0x67) { r.quantity = Quantity::ExtTemp; r.unit = "°C"; r.exp10 = static_cast<int8_t>((c & 3) - 3); }
  else if (c <= 0x6B) { r.quantity = Quantity::Pressure; r.unit = "bar"; r.exp10 = static_cast<int8_t>((c & 3) - 3); }
  else if (c == 0x6C) { r.quantity = Quantity::Date; }
  else if (c == 0x6D) { r.quantity = Quantity::DateTime; }
  else if (c == 0x6E) { r.quantity = Quantity::Hca; r.unit = "HCA"; }
  else if (c == 0x78) { r.quantity = Quantity::FabricationNo; }
  else if (c == 0x79) { r.quantity = Quantity::EnhancedId; }
  else if (c == 0x7A) { r.quantity = Quantity::BusAddress; }
  else { r.quantity = Quantity::Other; }
}

void decodeDate(Record& r, const uint8_t* p, size_t n) {
  r.is_date = true;
  if (r.quantity == Quantity::Date && n == 2) {  // type G
    if (p[0] == 0xFF && p[1] == 0xFF) return;
    r.day = p[0] & 0x1F;
    r.month = p[1] & 0x0F;
    r.year = static_cast<uint16_t>(2000 + (((p[0] & 0xE0) >> 5) | ((p[1] & 0xF0) >> 1)));
    r.date_valid = r.day >= 1 && r.day <= 31 && r.month >= 1 && r.month <= 12;
  } else if (r.quantity == Quantity::DateTime && n == 6) {  // type I (with seconds)
    if (p[1] & 0x80) return;  // IV
    r.minute = p[1] & 0x3F;
    r.hour = p[2] & 0x1F;
    r.day = p[3] & 0x1F;
    r.month = p[4] & 0x0F;
    r.year = static_cast<uint16_t>(2000 + (((p[3] & 0xE0) >> 5) | ((p[4] & 0xF0) >> 1)));
    r.date_valid = r.day >= 1 && r.day <= 31 && r.month >= 1 && r.month <= 12 && r.hour < 24 && r.minute < 60;
  } else if (r.quantity == Quantity::DateTime && n == 4) {  // type F
    if (p[0] & 0x80) return;  // IV: invalid
    r.minute = p[0] & 0x3F;
    r.hour = p[1] & 0x1F;
    r.day = p[2] & 0x1F;
    r.month = p[3] & 0x0F;
    r.year = static_cast<uint16_t>(2000 + (((p[2] & 0xE0) >> 5) | ((p[3] & 0xF0) >> 1)));
    r.date_valid = r.day >= 1 && r.day <= 31 && r.month >= 1 && r.month <= 12 && r.hour < 24 && r.minute < 60;
  }
}

}  // namespace

DecodeResult parseRecords(const uint8_t* apl, size_t len, RecordCallback cb, void* ctx) {
  size_t p = 0;
  while (p < len) {
    const uint8_t dif = apl[p];
    if (dif == 0x2F) { ++p; continue; }                    // idle filler
    if (dif == 0x0F || dif == 0x1F) return DecodeResult::Ok;  // manufacturer specific data follows
    Record r;
    r.offset = p;
    r.dif = dif;
    ++p;
    r.function = static_cast<RecordFunction>((dif >> 4) & 0x03);
    r.storage = (dif >> 6) & 0x01;
    const uint8_t dfield = dif & 0x0F;
    bool ext = dif & 0x80;
    int nd = 0;
    while (ext) {
      if (p >= len) return DecodeResult::Truncated;
      if (nd >= 10) return DecodeResult::UnsupportedFormat;
      const uint8_t dife = apl[p++];
      // Storage number: DIF bit 6 is the LSB, each DIFE adds 4 bits at bit
      // (1 + 4*nd). Only accumulate while the shift stays inside the 32-bit
      // field; from the ninth DIFE (nd == 8) the shift would reach 33 and be
      // undefined behaviour. The firmware uses only storage < 256 anyway, so
      // the dropped high bits never matter; keep consuming the chain so the
      // VIF that follows is still found.
      const unsigned storage_shift = 1u + 4u * static_cast<unsigned>(nd);
      if (storage_shift < 32) r.storage |= static_cast<uint32_t>(dife & 0x0F) << storage_shift;
      r.tariff |= static_cast<uint8_t>(((dife >> 4) & 0x03) << (2 * nd));
      r.subunit |= static_cast<uint8_t>(((dife >> 6) & 0x01) << nd);
      ext = dife & 0x80;
      ++nd;
    }
    if (p >= len) return DecodeResult::Truncated;
    uint8_t vif = apl[p++];
    bool plain_text = false;
    if (vif == 0xFD || vif == 0xFB) {
      r.vif_ext_table = vif;
      if (p >= len) return DecodeResult::Truncated;
      vif = apl[p++];
    } else if ((vif & 0x7F) == 0x7F) {
      r.vif_ext_table = 0xFF;  // manufacturer specific VIF
    } else if ((vif & 0x7F) == 0x7C) {
      plain_text = true;
      r.vif_ext_table = 0x7C;
    }
    r.vif = vif & 0x7F;
    ext = vif & 0x80;
    while (ext) {
      if (p >= len) return DecodeResult::Truncated;
      if (r.vife_count >= 10) return DecodeResult::UnsupportedFormat;
      const uint8_t vife = apl[p++];
      if (r.vife_count == 0) r.vife0 = vife;
      ext = vife & 0x80;
      r.vife_count++;
    }
    if (plain_text) {  // length byte + ASCII unit follow the VIF(E)s
      if (p >= len) return DecodeResult::Truncated;
      p += 1 + apl[p];
      if (p > len) return DecodeResult::Truncated;
    }
    size_t dlen = 0;
    bool bcd = false, real = false, variable = false;
    switch (dfield) {
      case 0x0: case 0x8: dlen = 0; break;
      case 0x1: dlen = 1; break;
      case 0x2: dlen = 2; break;
      case 0x3: dlen = 3; break;
      case 0x4: dlen = 4; break;
      case 0x5: dlen = 4; real = true; break;
      case 0x6: dlen = 6; break;
      case 0x7: dlen = 8; break;
      case 0x9: dlen = 1; bcd = true; break;
      case 0xA: dlen = 2; bcd = true; break;
      case 0xB: dlen = 3; bcd = true; break;
      case 0xC: dlen = 4; bcd = true; break;
      case 0xE: dlen = 6; bcd = true; break;
      case 0xD: {
        if (p >= len) return DecodeResult::Truncated;
        const uint8_t lvar = apl[p++];
        if (lvar <= 0xBF) dlen = lvar;                         // ASCII string
        else if (lvar >= 0xC0 && lvar <= 0xDF) dlen = lvar & 0x0F;  // BCD (+/-)
        else if (lvar >= 0xE0 && lvar <= 0xEF) dlen = lvar - 0xE0;  // binary
        else return DecodeResult::UnsupportedFormat;
        variable = true;
        break;
      }
      default: return DecodeResult::UnsupportedFormat;
    }
    if (p + dlen > len) return DecodeResult::Truncated;
    r.data_len = static_cast<uint8_t>(dlen);
    r.data_offset = p;
    if (dlen == 0) r.coding = Coding::None;
    else if (variable) r.coding = apl[p - 1] <= 0xBF ? Coding::Ascii : Coding::Binary;
    else if (bcd) r.coding = Coding::Bcd;
    else if (real) r.coding = Coding::Real;
    else r.coding = Coding::Int;
    classify(r);
    const uint8_t* dp = apl + p;
    const bool std_table = r.vif_ext_table == 0 || r.vif_ext_table == 0xFD || r.vif_ext_table == 0xFB;
    if (r.quantity == Quantity::BatteryChangeDate) {
      r.quantity = Quantity::Date;
      r.name = "battery_change_date";
    }
    if ((r.quantity == Quantity::Date || r.quantity == Quantity::DateTime) && !bcd && !variable && std_table) {
      decodeDate(r, dp, dlen);
    } else if (!variable && dlen > 0 && std_table && (r.quantity != Quantity::Other || r.vif_ext_table == 0)) {
      if (bcd) {
        r.has_value = readBcd(dp, dlen, r.mantissa);
      } else if (real) {
        float f;
        memcpy(&f, dp, 4);
        if (f == f && f < 1e12f && f > -1e12f) {  // not NaN, not huge
          r.mantissa = static_cast<int64_t>(f * 1000.0f + (f >= 0 ? 0.5f : -0.5f));
          r.exp10 = static_cast<int8_t>(r.exp10 - 3);
          r.has_value = true;
        }
      } else if (isIdentifierQuantity(r.quantity)) {
        uint64_t u = 0;
        for (size_t i = 0; i < dlen && i < 8; ++i) u |= static_cast<uint64_t>(dp[i]) << (8 * i);
        r.mantissa = static_cast<int64_t>(u);
        r.has_value = true;
      } else {
        r.mantissa = readInt(dp, dlen);
        r.has_value = true;
      }
    }
    p += dlen;
    if (cb && !cb(r, ctx)) return DecodeResult::Ok;
  }
  return DecodeResult::Ok;
}

bool isIdentifierQuantity(Quantity q) {
  switch (q) {
    case Quantity::ErrorFlags: case Quantity::DigitalInput: case Quantity::DigitalOutput:
    case Quantity::ModelVersion: case Quantity::HardwareVersion: case Quantity::FirmwareVersion:
    case Quantity::SoftwareVersion: case Quantity::ParameterSet: case Quantity::Customer:
    case Quantity::CustomerLocation: case Quantity::FabricationNo: case Quantity::EnhancedId:
    case Quantity::BusAddress: case Quantity::AccessNumber: case Quantity::CumulationCounter:
    case Quantity::ResetCounter:
      return true;
    default:
      return false;
  }
}

const char* key(Extra e) {
  switch (e) {
    case Extra::DueValue: return "due_value";
    case Extra::DueDate: return "due_date";
    case Extra::MonthValue: return "month_value";
    case Extra::MonthDate: return "month_date";
    case Extra::Volume: return "volume";
    case Extra::Flow: return "flow";
    case Extra::FlowTemp: return "flow_temperature";
    case Extra::ReturnTemp: return "return_temperature";
    case Extra::TempDiff: return "temperature_difference";
    case Extra::ExtTemp: return "external_temperature";
    case Extra::Power: return "power";
    case Extra::ErrorDate: return "error_date";
    case Extra::BatteryDays: return "battery_days";
    case Extra::BatteryPercent: return "battery_percent";
    case Extra::BatteryVoltage: return "battery_voltage";
    default: return "unknown";
  }
}

bool decodeQdsWalkBy(const uint8_t* b, size_t n, QdsWalkBy& w) {
  w = QdsWalkBy{};
  if (n != 53 || b[1] != 0x82) return false;  // not a type 2 WalkByDataSet
  if (b[4] == 0x35) {                          // AES encrypted body: key required
    w.encrypted = true;
    return false;
  }
  // Fixed header bytes [0]=00 [3]=00 [4]=00; byte 9 = VIF of the readings
  // with a medium marker (water [8]=C1, heat [7]=07 [8]=C0; per wmbusmeters
  // drivers qwaterv2/qheatv2/qcaloric). Anything else is not interpreted.
  if (b[4] != 0x00) return false;
  const bool fixed = b[0] == 0x00 && b[3] == 0x00;
  switch (b[9]) {
    case 0x13:  // volume, litres
      if (!fixed || b[8] != 0xC1) return false;
      w.quantity = Quantity::Volume; w.unit = "m³"; w.exp10 = -3;
      break;
    case 0x05: case 0x06: case 0x0D: case 0x0E:  // energy 0.1/1 kWh, 0.1/1 MJ
      if (!fixed || b[7] != 0x07 || b[8] != 0xC0) return false;
      w.quantity = Quantity::Energy;
      w.unit = (b[9] <= 0x06) ? "kWh" : "MJ";
      w.exp10 = (b[9] == 0x05 || b[9] == 0x0D) ? -1 : 0;
      break;
    case 0x6E:  // heat cost allocation units (Q caloric: bytes 0..8 not fixed)
      w.quantity = Quantity::Hca; w.unit = "HCA"; w.exp10 = 0;
      break;
    default:
      return false;
  }
  auto date = [](const uint8_t* p, Record& r) {
    r = Record{};
    r.quantity = Quantity::Date;
    decodeDate(r, p, 2);
  };
  auto bcd4 = [](const uint8_t* p, int32_t& out) {
    int64_t v = 0;
    if (!readBcd(p, 4, v) || v < 0) return false;
    out = static_cast<int32_t>(v);
    return true;
  };
  date(b + 10, w.error_date);
  w.has_total = bcd4(b + 12, w.total);
  date(b + 16, w.due_date);
  w.has_due = bcd4(b + 18, w.due);
  date(b + 22, w.month_date);
  w.has_month = bcd4(b + 24, w.month);
  w.valid = true;
  return true;
}

namespace {

struct ValCand { uint8_t storage; Quantity q; int8_t exp10; int32_t mantissa; const char* unit; };
struct DateCand { uint8_t storage; bool valid; uint16_t year; uint8_t month, day; };

struct ReadCtx {
  Reading* rd;
  const uint8_t* apl;
  bool qds;
  ValCand vals[6];
  uint8_t nv;
  DateCand dates[6];
  uint8_t nd;
  bool has_wb;
  QdsWalkBy wb;
  const Header* h;
  int flag_drv;     // wmbus_flags driver of this device type, -1 none
  bool flag_done;   // flag_drv looked up
};

bool fitsInt32(int64_t v) { return v >= INT32_MIN && v <= INT32_MAX; }

void setNumber(ExtraValue& x, const Record& r) {
  x = ExtraValue{};
  x.present = true;
  x.exp10 = r.exp10;
  x.mantissa = static_cast<int32_t>(r.mantissa);
  x.unit = r.unit;
  x.storage = static_cast<uint8_t>(r.storage);
}

void setDate(ExtraValue& x, bool valid, uint16_t y, uint8_t m, uint8_t d, uint8_t storage) {
  x = ExtraValue{};
  x.present = true;
  x.is_date = true;
  x.date_valid = valid;
  if (valid) {
    x.year = y;
    x.month = m;
    x.day = d;
  }
  x.storage = storage;
}

void addDateCand(ReadCtx& c, uint8_t storage, const Record& r) {
  for (uint8_t i = 0; i < c.nd; ++i)
    if (c.dates[i].storage == storage) return;
  if (c.nd < 6) c.dates[c.nd++] = {storage, r.date_valid, r.year, r.month, r.day};
}

void addValCand(ReadCtx& c, uint8_t storage, Quantity q, int8_t e, int32_t m, const char* unit) {
  for (uint8_t i = 0; i < c.nv; ++i)
    if (c.vals[i].storage == storage && c.vals[i].q == q) return;
  if (c.nv < 6) c.vals[c.nv++] = {storage, q, e, m, unit};
}

// A single combinable VIFE that does not change what the value means
// (EN 13757-3 table 15): 0x00 "no error" (ABB B23), 0x3A uncorrected meter
// unit and 0x3E value at base conditions (gas meters, e.g. Itron Cyble Gas,
// Diehl Aerius, Apator Unismart). Before 1.0.0-beta.2 such values were never
// the main value.
bool neutralVife(const Record& r) {
  if (r.vife_count == 0) return true;
  if (r.vife_count != 1 || r.vif_ext_table == 0xFF || r.vif_ext_table == 0x7C) return false;
  const uint8_t q = r.vife0;  // extension bit clear: it is the only VIFE
  return q == 0x00 || q == 0x3A || q == 0x3E;
}

bool readingCb(const Record& r, void* ctx) {
  ReadCtx& c = *static_cast<ReadCtx*>(ctx);
  Reading& rd = *c.rd;
  rd.records++;
  const bool plain = r.tariff == 0 && r.subunit == 0 && r.vif_ext_table == 0 && neutralVife(r);
  const bool inst = r.function == RecordFunction::Instantaneous;
  const bool base = plain && inst && r.storage == 0;
  const bool cumulative =
      r.quantity == Quantity::Volume || r.quantity == Quantity::Energy || r.quantity == Quantity::Hca;
  // Main value: the first cumulative value of the current period. Energy in
  // MWh/GJ and volume in 100 m3 come from the extension table 0xFB (e.g.
  // Kamstrup Multical). On heat and cooling meters energy wins over a volume
  // that came first (before 1.0.0-beta.2 the volume became the main value).
  const bool plain_fb = r.tariff == 0 && r.subunit == 0 && neutralVife(r) &&
                        (r.vif_ext_table == 0 || r.vif_ext_table == 0xFB);
  if (plain_fb && inst && r.storage == 0 && r.has_value && cumulative && !(r.flags & kRecNoPrimary)) {
    const uint8_t t = c.h->ident_type;
    const bool heat = t == 0x04 || t == 0x0A || t == 0x0B || t == 0x0C || t == 0x0D;
    if (!rd.has_value ||
        (heat && rd.value.quantity == Quantity::Volume && r.quantity == Quantity::Energy)) {
      rd.value = r;
      rd.has_value = true;
    }
  }
  if (base && r.is_date && r.date_valid && !rd.has_datetime) {
    rd.datetime = r;
    rd.has_datetime = true;
  }
  Extras& ex = rd.extras;
  // Stored values (storage > 0) and their dates.
  if (plain && inst && r.storage > 0 && r.storage < 256) {
    if (cumulative && r.has_value && fitsInt32(r.mantissa))
      addValCand(c, static_cast<uint8_t>(r.storage), r.quantity, r.exp10, static_cast<int32_t>(r.mantissa), r.unit);
    if (r.quantity == Quantity::Date && r.is_date) addDateCand(c, static_cast<uint8_t>(r.storage), r);
  }
  // Error date.
  if (plain && r.function == RecordFunction::DuringError && r.storage == 0 && r.quantity == Quantity::Date &&
      r.is_date)
    setDate(ex.v[static_cast<size_t>(Extra::ErrorDate)], r.date_valid, r.year, r.month, r.day, 0);
  // Instantaneous physical values.
  if (base && r.has_value && fitsInt32(r.mantissa)) {
    Extra slot = Extra::Count;
    switch (r.quantity) {
      case Quantity::VolumeFlow: slot = Extra::Flow; break;
      case Quantity::FlowTemp: slot = Extra::FlowTemp; break;
      case Quantity::ReturnTemp: slot = Extra::ReturnTemp; break;
      case Quantity::TempDiff: slot = Extra::TempDiff; break;
      case Quantity::ExtTemp: slot = Extra::ExtTemp; break;
      case Quantity::Power: slot = Extra::Power; break;
      case Quantity::Volume: slot = Extra::Volume; break;  // dropped later if it is the primary value
      default: break;
    }
    ExtraValue* x = slot == Extra::Count ? nullptr : &ex.v[static_cast<size_t>(slot)];
    if (x && !x->present) setNumber(*x, r);
  }
  // Battery: remaining lifetime (or percent on Axioma), voltage of battery
  // powered devices (not of electricity meters, there it is the mains).
  const bool base_any = inst && r.storage == 0 && r.tariff == 0 && r.subunit == 0 && !(r.flags & kRecSynthetic);
  auto flagDrv = [&]() {
    if (!c.flag_done) {
      c.flag_drv = flagDriverFor(c.h->ident_m, c.h->ident_version, c.h->ident_type);
      c.flag_done = true;
    }
    return c.flag_drv;
  };
  if (base_any && r.has_value && r.quantity == Quantity::RemainingBattery && fitsInt32(r.mantissa)) {
    const FlagDriver* d = flagDriver(flagDrv());
    if (d && d->fd74_percent && r.data_len == 1) {
      ExtraValue& x = ex.v[static_cast<size_t>(Extra::BatteryPercent)];
      setNumber(x, r);
      x.unit = "%";
      x.exp10 = 0;
    } else {
      setNumber(ex.v[static_cast<size_t>(Extra::BatteryDays)], r);
    }
  }
  if (base_any && r.has_value && r.quantity == Quantity::Voltage && r.vife_count == 0 && c.h->ident_type != 0x02 &&
      fitsInt32(r.mantissa) && !ex.v[static_cast<size_t>(Extra::BatteryVoltage)].present)
    setNumber(ex.v[static_cast<size_t>(Extra::BatteryVoltage)], r);
  // Ei6500 detector head word (84 40 FF 2C): battery voltage and low battery bit.
  if (rd.driver == Driver::EiSmoke && r.dif == 0x84 && r.vif_ext_table == 0xFF && r.vife_count >= 1 &&
      (r.vife0 & 0x7F) == 0x2C && r.data_len == 4) {
    const uint8_t* p = c.apl + r.data_offset;
    const uint32_t raw = p[0] | (p[1] << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    ExtraValue& x = ex.v[static_cast<size_t>(Extra::BatteryVoltage)];
    x = ExtraValue{};
    x.present = true;
    x.mantissa = 225 + 5 * static_cast<int32_t>((raw >> 8) & 0x0F);
    x.exp10 = -2;
    x.unit = "V";
    ex.battery_known = true;
    if (raw & 0x1000) ex.battery_low = true;  // LOW_BATTERY_FAULT
  }
  // Manufacturer status flags with a known meaning (wmbus_flags).
  if (rd.driver != Driver::EiSmoke && r.has_value && r.data_len <= 4 && !(r.flags & kRecSynthetic)) {
    const int drv = flagDrv();
    const int rule = drv >= 0 ? flagRuleFor(drv, r, c.apl) : -1;
    if (rule >= 0) {
      const uint32_t v = static_cast<uint32_t>(r.mantissa);
      char t[96];
      bool batt = false;
      flagText(rule, v, t, sizeof(t), &batt);
      if (flagRule(rule)->battery) ex.battery_known = true;
      if (batt) ex.battery_low = true;
      if (!ex.has_flags) {
        ex.has_flags = true;
        ex.flags_rule = static_cast<int16_t>(rule);
        ex.flags = v;
      }
    }
  }
  // QUNDIS walk-by block (manufacturer specific record 0D FF 5F).
  if (c.qds && !c.has_wb && r.dif == 0x0D && r.vif_ext_table == 0xFF && r.vife_count >= 1 &&
      (r.vife0 & 0x7F) == 0x5F) {
    decodeQdsWalkBy(c.apl + r.data_offset, r.data_len, c.wb);
    c.has_wb = c.wb.valid;
    if (c.wb.encrypted) rd.walk_by_encrypted = true;
  }
  return true;
}

void finishExtras(ReadCtx& c, const Header& h) {
  Reading& rd = *c.rd;
  Extras& ex = rd.extras;
  if (c.has_wb) {
    const QdsWalkBy& w = c.wb;
    if (!rd.has_value && w.has_total) {
      rd.value = Record{};
      rd.value.quantity = w.quantity;
      rd.value.unit = w.unit;
      rd.value.exp10 = w.exp10;
      rd.value.mantissa = w.total;
      rd.value.has_value = true;
      rd.value.dif = 0x0D;
      rd.value.vif = 0x13;
      rd.has_value = true;
      rd.value_from_walk_by = true;
    }
    if (w.has_due) addValCand(c, 1, w.quantity, w.exp10, w.due, w.unit);
    if (w.has_month) addValCand(c, 17, w.quantity, w.exp10, w.month, w.unit);
    addDateCand(c, 1, w.due_date);
    addDateCand(c, 17, w.month_date);
    ExtraValue& ed = ex.v[static_cast<size_t>(Extra::ErrorDate)];
    if (!ed.present)
      setDate(ed, w.error_date.date_valid, w.error_date.year, w.error_date.month, w.error_date.day, 0);
  }
  const bool have_q = rd.has_value;
  const Quantity q = rd.value.quantity;
  if (have_q && q == Quantity::Volume) ex.v[static_cast<size_t>(Extra::Volume)] = ExtraValue{};
  auto dateFor = [&](uint8_t storage) -> const DateCand* {
    for (uint8_t i = 0; i < c.nd; ++i)
      if (c.dates[i].storage == storage) return &c.dates[i];
    return nullptr;
  };
  auto setVal = [](ExtraValue& x, const ValCand& v) {
    x = ExtraValue{};
    x.present = true;
    x.exp10 = v.exp10;
    x.mantissa = v.mantissa;
    x.unit = v.unit;
    x.storage = v.storage;
  };
  if (const DateCand* d = dateFor(1))
    setDate(ex.v[static_cast<size_t>(Extra::DueDate)], d->valid, d->year, d->month, d->day, 1);
  const ValCand* month = nullptr;
  uint32_t month_key = 0;
  for (uint8_t i = 0; have_q && i < c.nv; ++i) {
    const ValCand& v = c.vals[i];
    if (v.q != q) continue;
    if (v.storage == 1) {
      setVal(ex.v[static_cast<size_t>(Extra::DueValue)], v);
      continue;
    }
    // Newest dated storage wins; undated ones only if nothing is dated.
    const DateCand* d = dateFor(v.storage);
    const uint32_t k = (d && d->valid)
                           ? (1u << 24) | (static_cast<uint32_t>(d->year) << 9) | (d->month << 5) | d->day
                           : 255u - v.storage;
    if (!month || k > month_key) {
      month = &v;
      month_key = k;
    }
  }
  if (month) {
    setVal(ex.v[static_cast<size_t>(Extra::MonthValue)], *month);
    if (const DateCand* d = dateFor(month->storage))
      setDate(ex.v[static_cast<size_t>(Extra::MonthDate)], d->valid, d->year, d->month, d->day, month->storage);
  }
  if (h.tpl == TplType::Short || h.tpl == TplType::Long) {
    ex.has_status = true;
    ex.status = h.status;
  }
}

}  // namespace

Reading decodeReading(const uint8_t* data, size_t len, const Header& h) {
  Reading rd;
  size_t apl = 0;
  DecodeResult why;
  if (!locateApl(data, len, h, apl, why)) {
    rd.result = why;
    return rd;
  }
  ReadCtx c{};
  c.rd = &rd;
  c.apl = data + apl;
  c.qds = h.m_field == 0x4493;
  c.h = &h;
  c.flag_drv = -1;
  rd.driver = selectDriver(h, data, len);
  if (rd.driver == Driver::DiehlIzar && !h.prios_plain) {
    rd.result = DecodeResult::Scrambled;  // not read for other people's meters
    return rd;
  }
  if (h.tpl == TplType::Mfct) {
    // Manufacturer specific layout: only with a driver for exactly this
    // layout, otherwise "unsupported format" (not "encrypted").
    if (!expandMfct(rd.driver, data + apl, len - apl, h, readingCb, &c)) {
      rd.driver = Driver::None;
      rd.result = DecodeResult::UnsupportedFormat;
      return rd;
    }
    rd.result = DecodeResult::Ok;
  } else if (rd.driver == Driver::None) {
    rd.result = DecodeResult::UnsupportedFormat;  // standard header, proprietary layout
    return rd;
  } else {
    rd.result = parseRecords(data + apl, len - apl, readingCb, &c);
  }
  if (rd.result == DecodeResult::Ok || rd.result == DecodeResult::Truncated) finishExtras(c, h);
  if (rd.result == DecodeResult::Ok && rd.records == 0) rd.result = DecodeResult::NoApplicationData;
  if (rd.result == DecodeResult::Ok && !rd.has_value && rd.walk_by_encrypted) rd.result = DecodeResult::Encrypted;
  return rd;
}

void formatDecimal(int64_t m, int8_t e, char* out, size_t cap) {
  if (cap == 0) return;
  char digits[32];
  const bool neg = m < 0;
  uint64_t u = neg ? static_cast<uint64_t>(-(m + 1)) + 1 : static_cast<uint64_t>(m);
  snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(u));
  size_t nd = strlen(digits);
  char buf[48];
  size_t o = 0;
  if (neg) buf[o++] = '-';
  if (e >= 0) {
    for (size_t i = 0; i < nd && o < sizeof(buf) - 1; ++i) buf[o++] = digits[i];
    if (u != 0)
      for (int i = 0; i < e && o < sizeof(buf) - 1; ++i) buf[o++] = '0';
  } else {
    const size_t frac = static_cast<size_t>(-e);
    if (nd <= frac) {
      buf[o++] = '0';
      buf[o++] = '.';
      for (size_t i = 0; i < frac - nd && o < sizeof(buf) - 1; ++i) buf[o++] = '0';
      for (size_t i = 0; i < nd && o < sizeof(buf) - 1; ++i) buf[o++] = digits[i];
    } else {
      for (size_t i = 0; i < nd - frac && o < sizeof(buf) - 1; ++i) buf[o++] = digits[i];
      buf[o++] = '.';
      for (size_t i = nd - frac; i < nd && o < sizeof(buf) - 1; ++i) buf[o++] = digits[i];
    }
  }
  buf[o] = 0;
  strlcpy(out, buf, cap);
}

}  // namespace wmbus
