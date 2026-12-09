#include "wmbus_values.h"

#include "wmbus_flags.h"

#include <stdio.h>
#include <string.h>

namespace wmbus {

namespace {

constexpr uint16_t kQDS = 0x4493;  // QUNDIS
constexpr uint16_t kTCH = 0x5068;  // Techem
constexpr uint16_t kEIE = 0x1525;  // Ei Electronics
constexpr uint16_t kBFW = 0x08D7;  // BFW

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

Record synthNumber(Quantity q, const char* unit, int8_t e, int64_t m, uint32_t storage, const char* name,
                   uint8_t flags = 0) {
  Record r;
  r.quantity = q;
  r.unit = unit;
  r.exp10 = e;
  r.mantissa = m;
  r.has_value = true;
  r.storage = storage;
  r.name = name;
  r.coding = Coding::Int;
  r.flags = static_cast<uint8_t>(kRecSynthetic | flags);
  return r;
}

Record synthDate(uint32_t storage, uint16_t y, uint8_t m, uint8_t d, const char* name, bool valid) {
  Record r;
  r.quantity = Quantity::Date;
  r.is_date = true;
  r.date_valid = valid && m >= 1 && m <= 12 && d >= 1 && d <= 31;
  if (r.date_valid) {
    r.year = y;
    r.month = m;
    r.day = d;
  }
  r.storage = storage;
  r.name = name;
  r.coding = Coding::Int;
  r.flags = kRecSynthetic;
  return r;
}

// Techem date words (layout per wmbusmeters mkradio3 / fhkvdataiii):
// previous (due) date: day bits 0-4, month bits 5-8, year bits 9-15 (2000+).
// current date: day bits 4-8, month bits 9-12; the year is not transmitted
// and follows from the previous date (the current date lies after it).
struct TchDates {
  uint16_t py;
  uint8_t pm, pd;
  uint16_t cy;
  uint8_t cm, cd;
};
TchDates tchDates(uint16_t prev, uint16_t curr, bool fix_zero) {
  TchDates t;
  t.pd = prev & 0x1F;
  t.pm = (prev >> 5) & 0x0F;
  t.py = static_cast<uint16_t>(prev >> 9);
  t.cd = (curr >> 4) & 0x1F;
  t.cm = (curr >> 9) & 0x0F;
  if (fix_zero) {  // FHKV data III reports day/month 0 at the start of a period
    if (t.cd == 0) t.cd = 1;
    if (t.cm == 0) t.cm = 12;
  }
  const bool next_year = (t.cm < t.pm) || (t.cm == t.pm && t.cd <= t.pd);
  t.cy = static_cast<uint16_t>(t.py + (next_year ? 1 : 0));
  t.py = static_cast<uint16_t>(t.py + 2000);
  t.cy = static_cast<uint16_t>(t.cy + 2000);
  return t;
}

bool emit(RecordCallback cb, void* ctx, const Record& r) { return cb ? cb(r, ctx) : true; }

// Techem MK Radio 3: tag, prev date, prev volume, curr date, curr volume
// (volumes in 0.1 m³). total = previous period + consumption since then.
bool expandMkRadio3(const uint8_t* p, size_t n, RecordCallback cb, void* ctx) {
  if (n < 9) return false;
  const uint16_t prev_date = le16(p + 1), prev = le16(p + 3), curr_date = le16(p + 5), curr = le16(p + 7);
  const TchDates t = tchDates(prev_date, curr_date, false);
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, static_cast<int64_t>(prev) + curr, 0, "total"))) return true;
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, prev, 1, "due_value"))) return true;
  if (!emit(cb, ctx, synthDate(1, t.py, t.pm, t.pd, "due_date", true))) return true;
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, curr, 0, "consumption_since_due", kRecNoPrimary)))
    return true;
  emit(cb, ctx, synthDate(0, t.cy, t.cm, t.cd, "current_date", true));
  return true;
}

// Diehl/Sappel IZAR PRIOS after descramblePrios (field positions as
// documented by wmbusmeters driver_izar). p starts after the CI byte:
// p[0..2] header bytes (transmit period, battery, alarms), p[3] not used,
// p[4] check byte 0x4B, then total and last month total in litres (LE32) and
// the date of the last month value.
bool expandIzar(const uint8_t* p, size_t n, RecordCallback cb, void* ctx) {
  if (n < 9 || p[4] != 0x4B) return false;
  const uint8_t* c = p + 4;  // descrambled content, c[0] = check byte
  const size_t cn = n - 4;
  auto le32 = [](const uint8_t* q) {
    return static_cast<uint32_t>(q[0]) | (static_cast<uint32_t>(q[1]) << 8) | (static_cast<uint32_t>(q[2]) << 16) |
           (static_cast<uint32_t>(q[3]) << 24);
  };
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -3, le32(c + 1), 0, "total"))) return true;
  if (cn > 8 && !emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -3, le32(c + 5), 1, "due_value"))) return true;
  if (cn > 10) {
    uint16_t y = static_cast<uint16_t>(((c[10] & 0xF0) >> 1) + ((c[9] & 0xE0) >> 5));
    y = static_cast<uint16_t>(y > 80 ? y + 1900 : y + 2000);
    if (!emit(cb, ctx, synthDate(1, y, c[10] & 0x0F, c[9] & 0x1F, "due_date", true))) return true;
  }
  // Remaining battery life in half years, transmit period 2^(n+2) s.
  if (!emit(cb, ctx, synthNumber(Quantity::RemainingBattery, "a", -1, (p[1] & 0x1F) * 5, 0, "remaining_battery_life",
                                 kRecNoPrimary)))
    return true;
  if (!emit(cb, ctx, synthNumber(Quantity::StorageInterval, "s", 0, 1LL << ((p[0] & 0x0F) + 2), 0, "transmit_period",
                                 kRecNoPrimary)))
    return true;
  // Alarm bits: general (p[0] bit 7), leakage now/before and meter blocked
  // (p[1] bits 7..5), p[2] back flow .. mechanical fraud before.
  const uint32_t alarms = (p[0] & 0x80 ? 0x10000u : 0u) | (static_cast<uint32_t>(p[1] & 0xE0) << 8) | p[2];
  Record a = synthNumber(Quantity::ErrorFlags, "", 0, alarms, 0, "alarms", kRecNoPrimary);
  emit(cb, ctx, a);
  return true;
}

// Techem MK Radio 4: 3 bytes, prev volume, 2 bytes, curr volume (0.1 m³).
bool expandMkRadio4(const uint8_t* p, size_t n, RecordCallback cb, void* ctx) {
  if (n < 9) return false;
  const uint16_t prev = le16(p + 3), curr = le16(p + 7);
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, static_cast<int64_t>(prev) + curr, 0, "total"))) return true;
  if (!emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, prev, 1, "due_value"))) return true;
  emit(cb, ctx, synthNumber(Quantity::Volume, "m³", -1, curr, 0, "consumption_since_due", kRecNoPrimary));
  return true;
}

// Techem FHKV data III: tag (01/11 or 0F + one extra byte), prev date,
// prev HCA, curr date, curr HCA, room and radiator temperature (0.01 °C).
bool expandFhkv3(const uint8_t* p, size_t n, RecordCallback cb, void* ctx) {
  size_t temps = 0;
  if (p[0] == 0x01 || p[0] == 0x11) temps = 9;
  else if (p[0] == 0x0F) temps = 10;
  else return false;
  if (n < temps + 4) return false;
  const TchDates t = tchDates(le16(p + 1), le16(p + 5), true);
  if (!emit(cb, ctx, synthNumber(Quantity::Hca, "HCA", 0, le16(p + 7), 0, "current_hca"))) return true;
  if (!emit(cb, ctx, synthDate(0, t.cy, t.cm, t.cd, "current_date", true))) return true;
  if (!emit(cb, ctx, synthNumber(Quantity::Hca, "HCA", 0, le16(p + 3), 1, "previous_hca"))) return true;
  if (!emit(cb, ctx, synthDate(1, t.py, t.pm, t.pd, "previous_date", true))) return true;
  if (!emit(cb, ctx, synthNumber(Quantity::ExtTemp, "°C", -2, le16(p + temps), 0, "temp_room"))) return true;
  emit(cb, ctx, synthNumber(Quantity::Temperature, "°C", -2, le16(p + temps + 2), 0, "temp_radiator"));
  return true;
}

// ---- value list ----------------------------------------------------------

struct EiRule {
  Quantity q;
  uint8_t storage, tariff, subunit;
  const char* name;
};
// Ei Electronics Ei6500-OMS field meanings (per wmbusmeters driver ei6500).
const EiRule kEiRules[] = {
    {Quantity::Date, 0, 1, 1, "last_alarm_date"},       {Quantity::CumulationCounter, 0, 1, 1, "alarm_counter"},
    {Quantity::DurationTariff, 0, 2, 1, "duration_removed"}, {Quantity::Date, 0, 2, 1, "last_remove_date"},
    {Quantity::CumulationCounter, 0, 2, 1, "removed_counter"}, {Quantity::Date, 0, 3, 1, "test_button_last_date"},
    {Quantity::CumulationCounter, 0, 3, 1, "test_button_counter"}, {Quantity::Date, 0, 2, 0, "installation_date"},
    {Quantity::Date, 1, 0, 0, "last_sound_check_date"},  {Quantity::DateTime, 0, 0, 0, "message_datetime"},
};

struct Flag {
  uint32_t bit;
  const char* name;
};
const Flag kIzarAlarms[] = {{0x10000, "GENERAL_ALARM"},
                            {0x8000, "LEAKAGE"},
                            {0x4000, "LEAKAGE_PREVIOUSLY"},
                            {0x2000, "METER_BLOCKED"},
                            {0x80, "BACK_FLOW"},
                            {0x40, "UNDERFLOW"},
                            {0x20, "OVERFLOW"},
                            {0x10, "SUBMARINE"},
                            {0x08, "SENSOR_FRAUD"},
                            {0x04, "SENSOR_FRAUD_PREVIOUSLY"},
                            {0x02, "MECHANICAL_FRAUD"},
                            {0x01, "MECHANICAL_FRAUD_PREVIOUSLY"}};
const Flag kEiErrorFlags[] = {{0x0200, "UNKNOWN_FIELD_C"}, {0x0400, "UNKNOWN_FIELD_CI"}, {0x0800, "UNKNOWN_RECORD"},
                              {0x1000, "ACCESS_RIGHT"},    {0x2000, "RECORD_SIZE"},      {0x4000, "RECORD_VALUE"},
                              {0x8000, "BAD_PASSWORD"}};
const Flag kEiHeadFlags[] = {{0x00000020, "SOUNDER_FAULT"},
                             {0x00000040, "TAMPER_WHILE_REMOVED"},
                             {0x00000080, "EOL_REACHED"},
                             {0x00001000, "LOW_BATTERY_FAULT"},
                             {0x00002000, "ALARM_SENSOR_FAULT"},
                             {0x00004000, "OBSTACLE_DETECTOR_FAULT"},
                             {0x00008000, "EOL_WITHIN_12_MONTH"},
                             {0x00020000, "ENV_CHANGED_SINCE_INSTALLATION"},
                             {0x00040000, "COMM_TO_HEAD_FAULT"},
                             {0x00080000, "INTERFERENCE_PREVENTING_OBSTACLE_DETECTION"},
                             {0x01000000, "OBSTACLE_DETECTED"},
                             {0x02000000, "SMOKE_DETECTOR_FULLY_COVERED"}};

void appendWord(char* out, size_t cap, const char* w) {
  const size_t l = strlen(out);
  if (l + 1 >= cap) return;
  snprintf(out + l, cap - l, "%s%s", l ? " " : "", w);
}

void flagsText(uint64_t v, const Flag* tab, size_t n, char* out, size_t cap) {
  out[0] = 0;
  uint64_t rest = v;
  for (size_t i = 0; i < n; ++i)
    if (v & tab[i].bit) {
      appendWord(out, cap, tab[i].name);
      rest &= ~static_cast<uint64_t>(tab[i].bit);
    }
  if (rest) {
    char b[20];
    snprintf(b, sizeof(b), "0x%llX", static_cast<unsigned long long>(rest));
    appendWord(out, cap, b);
  }
  if (!out[0]) strlcpy(out, "OK", cap);
}

void tplStatusText(uint8_t s, bool eie, char* out, size_t cap) {
  out[0] = 0;
  static const char* const app[] = {nullptr, "BUSY", "ERROR", "ABNORMAL"};
  if (app[s & 3]) appendWord(out, cap, app[s & 3]);
  if (s & 0x04) appendWord(out, cap, "POWER_LOW");
  if (s & 0x08) appendWord(out, cap, "PERMANENT_ERROR");
  if (s & 0x10) appendWord(out, cap, "TEMPORARY_ERROR");
  uint8_t m = s & 0xE0;
  if (eie && (m & 0x40)) {
    appendWord(out, cap, "RTC_INVALID");
    m &= ~0x40;
  }
  if (m) {
    char b[16];
    snprintf(b, sizeof(b), "MFCT_0x%02X", m);
    appendWord(out, cap, b);
  }
  if (!out[0]) strlcpy(out, "OK", cap);
}

struct ValCtx {
  ValueCallback cb;
  void* user;
  const uint8_t* apl;
  const Header* h;
  Driver driver;
  uint16_t count;
  bool stop;
  int flag_drv;    // wmbus_flags driver, looked up on first use
  bool flag_done;
};

bool deliver(ValCtx& c, Value& v) {
  c.count++;
  if (c.cb && !c.cb(v, c.user)) c.stop = true;
  return !c.stop;
}

void makeKey(const Record& r, Driver d, char* out, size_t cap) {
  const char* base = r.name;
  char tmp[16];
  if (!base && d == Driver::EiSmoke) {
    for (const EiRule& e : kEiRules)
      if (e.q == r.quantity && e.storage == r.storage && e.tariff == r.tariff && e.subunit == r.subunit &&
          r.function == RecordFunction::Instantaneous) {
        base = e.name;
        break;
      }
    if (!base && r.quantity == Quantity::ErrorFlags) base = "status";
  }
  const bool generic = base == nullptr;
  if (!base) {
    if (r.vif_ext_table == 0xFF) snprintf(tmp, sizeof(tmp), "mfct_%02x", r.vife_count ? (r.vife0 & 0x7F) : 0);
    else if (r.quantity == Quantity::Other || r.quantity == Quantity::Unknown)
      snprintf(tmp, sizeof(tmp), "%s%02x", r.vif_ext_table == 0xFD ? "fd_" : (r.vif_ext_table == 0xFB ? "fb_" : "vif_"),
               r.vif);
    else strlcpy(tmp, toString(r.quantity), sizeof(tmp));
    base = tmp;
  }
  strlcpy(out, base, cap);
  if (!generic) return;
  auto add = [&](const char* fmt, unsigned v) {
    const size_t o = strlen(out);
    if (o + 1 < cap) snprintf(out + o, cap - o, fmt, v);
  };
  auto addStr = [&](const char* s) {
    const size_t o = strlen(out);
    if (o + 1 < cap) strlcpy(out + o, s, cap - o);
  };
  if (r.vife_count && r.vif_ext_table != 0xFF) {
    // Combinable VIFE (EN 13757-3 table 15): direction of accumulation.
    const uint8_t q = r.vife0 & 0x7F;
    if (q == 0x3B) addStr("_forward");
    else if (q == 0x3C) addStr("_backward");
    else add("_x%02x", q);
  }
  if (r.function == RecordFunction::Maximum) addStr("_max");
  else if (r.function == RecordFunction::Minimum) addStr("_min");
  else if (r.function == RecordFunction::DuringError) addStr("_at_error");
  if (r.storage) add("_s%u", static_cast<unsigned>(r.storage));
  if (r.tariff) add("_t%u", r.tariff);
  if (r.subunit) add("_u%u", r.subunit);
}

void baseValue(const Record& r, Value& v) {
  v = Value{};
  v.quantity = r.quantity;
  v.unit = r.unit ? r.unit : "";
  v.storage = r.storage;
  v.tariff = r.tariff;
  v.subunit = r.subunit;
  v.function = r.function;
  v.synthetic = r.flags & kRecSynthetic;
  v.dif = r.dif;
  v.vif = r.vif;
  v.vif_ext = r.vif_ext_table;
  v.vife_count = r.vife_count;
  v.vife0 = r.vife0;
  v.text[0] = 0;
}

void hexText(const uint8_t* p, size_t n, char* out, size_t cap) {
  static const char hx[] = "0123456789ABCDEF";
  size_t o = 0;
  for (size_t i = 0; i < n && o + 2 < cap; ++i) {
    out[o++] = hx[p[i] >> 4];
    out[o++] = hx[p[i] & 0x0F];
  }
  out[o] = 0;
}

// Ei6500 detector head word (DIF/VIF 84 40 FF 2C), per wmbusmeters ei6500.
bool eiHead(ValCtx& c, const Record& r, const uint8_t* p) {
  const uint32_t raw = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
  Value v;
  baseValue(r, v);
  v.synthetic = true;
  strlcpy(v.key, "dust_level", sizeof(v.key));
  v.quantity = Quantity::Dimensionless;
  v.unit = "";
  v.mantissa = raw & 0x1F;
  if (!deliver(c, v)) return false;
  strlcpy(v.key, "battery_voltage", sizeof(v.key));
  v.quantity = Quantity::Voltage;
  v.unit = "V";
  v.mantissa = 225 + 5 * static_cast<int64_t>((raw >> 8) & 0x0F);
  v.exp10 = -2;
  if (!deliver(c, v)) return false;
  static const char* const dist[] = {"SEODS_NOT_COMPLETED", "", "45_TO_60_CM", "38_TO_53_CM",
                                     "33_TO_48_CM",          "28_TO_40_CM", "20_TO_33_CM", "0_TO_25_CM"};
  strlcpy(v.key, "obstacle_distance", sizeof(v.key));
  v.kind = ValueKind::Text;
  v.quantity = Quantity::Text;
  v.unit = "";
  v.exp10 = 0;
  v.mantissa = (raw >> 20) & 0x07;
  strlcpy(v.text, dist[(raw >> 20) & 0x07], sizeof(v.text));
  if (!deliver(c, v)) return false;
  strlcpy(v.key, "head_status", sizeof(v.key));
  v.kind = ValueKind::Flags;
  v.quantity = Quantity::ErrorFlags;
  v.mantissa = raw;
  // Flag bits only: dust level, battery level and distance are values.
  {
    const uint32_t flags = raw & 0xFF8FF0E0u;
    flagsText(flags & ~0x00010000u, kEiHeadFlags, sizeof(kEiHeadFlags) / sizeof(kEiHeadFlags[0]), v.text,
              sizeof(v.text));
    if (!(raw & 0x00010000u)) {
      if (!strcmp(v.text, "OK")) v.text[0] = 0;
      appendWord(v.text, sizeof(v.text), "SEODS_NOT_YET_COMPLETED");
    }
    if ((raw & 0x1C) == 0x1C) {
      if (!strcmp(v.text, "OK")) v.text[0] = 0;
      appendWord(v.text, sizeof(v.text), "CLEANING_RECOMMENDED");
    }
  }
  return deliver(c, v);
}

bool recordToValue(const Record& r, void* ctxp) {
  ValCtx& c = *static_cast<ValCtx*>(ctxp);
  const uint8_t* dp = (r.flags & kRecSynthetic) ? nullptr : c.apl + r.data_offset;
  // QUNDIS walk-by block: decode and expand instead of a raw value.
  if (dp && c.driver == Driver::QdsWalkBy && r.dif == 0x0D && r.vif_ext_table == 0xFF && r.vife_count >= 1 &&
      (r.vife0 & 0x7F) == 0x5F && r.data_len == 53) {
    QdsWalkBy w;
    if (decodeQdsWalkBy(dp, r.data_len, w)) {
      expandQdsWalkBy(w, dp, recordToValue, ctxp);
      return !c.stop;
    }
    Value v;
    baseValue(r, v);
    strlcpy(v.key, "qds_walk_by", sizeof(v.key));
    v.kind = ValueKind::Text;
    v.quantity = Quantity::Text;
    strlcpy(v.text, w.encrypted ? "encrypted" : "unknown_layout", sizeof(v.text));
    return deliver(c, v);
  }
  if (dp && c.driver == Driver::EiSmoke && r.vif_ext_table == 0xFF && r.vife_count >= 1 &&
      (r.vife0 & 0x7F) == 0x2C && r.data_len == 4 && r.coding == Coding::Int)
    return eiHead(c, r, dp);

  // Manufacturer status flags with a known meaning, Axioma battery percent.
  if (dp && c.driver != Driver::EiSmoke && r.has_value && r.data_len <= 4) {
    if (!c.flag_done) {
      c.flag_drv = flagDriverFor(c.h->ident_m, c.h->ident_version, c.h->ident_type);
      c.flag_done = true;
    }
    const int rule = c.flag_drv >= 0 ? flagRuleFor(c.flag_drv, r, c.apl) : -1;
    if (rule >= 0) {
      Value v;
      baseValue(r, v);
      strlcpy(v.key, flagRule(rule)->field, sizeof(v.key));
      v.kind = ValueKind::Flags;
      v.quantity = Quantity::ErrorFlags;
      v.unit = "";
      v.mantissa = static_cast<uint32_t>(r.mantissa);
      flagText(rule, static_cast<uint32_t>(r.mantissa), v.text, sizeof(v.text));
      return deliver(c, v);
    }
    const FlagDriver* fd = flagDriver(c.flag_drv);
    if (fd && fd->fd74_percent && r.quantity == Quantity::RemainingBattery && r.data_len == 1) {
      Value v;
      baseValue(r, v);
      strlcpy(v.key, "battery_percent", sizeof(v.key));
      v.unit = "%";
      v.mantissa = r.mantissa;
      v.exp10 = 0;
      return deliver(c, v);
    }
  }
  Value v;
  baseValue(r, v);
  makeKey(r, c.driver, v.key, sizeof(v.key));
  if (r.is_date) {
    v.kind = r.quantity == Quantity::DateTime ? ValueKind::DateTime : ValueKind::Date;
    v.valid = r.date_valid;
    v.year = r.year;
    v.month = r.month;
    v.day = r.day;
    v.hour = r.hour;
    v.minute = r.minute;
    return deliver(c, v);
  }
  if (r.coding == Coding::Ascii && dp) {  // ASCII, transmitted last character first
    v.kind = ValueKind::Text;
    size_t o = 0;
    for (size_t i = r.data_len; i-- > 0 && o + 1 < sizeof(v.text);) {
      const char ch = static_cast<char>(dp[i]);
      v.text[o++] = (ch >= 0x20 && ch < 0x7F) ? ch : '?';
    }
    v.text[o] = 0;
    return deliver(c, v);
  }
  if (!r.has_value) {  // not interpretable: raw hex (own telegrams only reach this code)
    v.kind = ValueKind::Text;
    v.valid = false;
    if (dp) hexText(dp, r.data_len, v.text, sizeof(v.text));
    return deliver(c, v);
  }
  if (r.quantity == Quantity::ErrorFlags || r.quantity == Quantity::DigitalInput ||
      r.quantity == Quantity::DigitalOutput) {
    v.kind = ValueKind::Flags;
    v.mantissa = r.mantissa;
    if (c.driver == Driver::EiSmoke && r.quantity == Quantity::ErrorFlags)
      flagsText(static_cast<uint64_t>(r.mantissa), kEiErrorFlags, sizeof(kEiErrorFlags) / sizeof(kEiErrorFlags[0]),
                v.text, sizeof(v.text));
    else if (c.driver == Driver::DiehlIzar && r.quantity == Quantity::ErrorFlags)
      flagsText(static_cast<uint64_t>(r.mantissa), kIzarAlarms, sizeof(kIzarAlarms) / sizeof(kIzarAlarms[0]), v.text,
                sizeof(v.text));
    else if (r.mantissa == 0)
      strlcpy(v.text, "OK", sizeof(v.text));
    else
      snprintf(v.text, sizeof(v.text), "0x%llX", static_cast<unsigned long long>(r.mantissa));
    return deliver(c, v);
  }
  if (isIdentifierQuantity(r.quantity) && r.quantity != Quantity::CumulationCounter &&
      r.quantity != Quantity::ResetCounter && r.quantity != Quantity::AccessNumber) {
    v.kind = ValueKind::Text;
    v.mantissa = r.mantissa;
    if (r.coding == Coding::Bcd && dp) {  // digits, leading zeros kept
      size_t o = 0;
      for (size_t i = r.data_len; i-- > 0 && o + 2 < sizeof(v.text);) {
        v.text[o++] = static_cast<char>('0' + ((dp[i] >> 4) & 0x0F));
        v.text[o++] = static_cast<char>('0' + (dp[i] & 0x0F));
      }
      v.text[o] = 0;
    } else {
      snprintf(v.text, sizeof(v.text), "0x%0*llX", r.data_len * 2, static_cast<unsigned long long>(r.mantissa));
    }
    return deliver(c, v);
  }
  v.kind = ValueKind::Number;
  v.mantissa = r.mantissa;
  v.exp10 = r.exp10;
  return deliver(c, v);
}

}  // namespace

const char* toString(ValueKind k) {
  switch (k) {
    case ValueKind::Number: return "number";
    case ValueKind::Date: return "date";
    case ValueKind::DateTime: return "datetime";
    case ValueKind::Text: return "text";
    case ValueKind::Flags: return "flags";
  }
  return "text";
}

Driver selectDriver(const Header& h, const uint8_t* data, size_t len) {
  if (!h.valid || !h.has_tpl_ci) return Driver::None;
  if (h.diehl_prios) return Driver::DiehlIzar;
  if (h.tpl == TplType::Mfct) {
    if (h.m_field != kTCH || h.tpl_ci > 0xA2) return Driver::None;
    const size_t p = static_cast<size_t>(h.tpl_offset) + 1;
    if (h.device_type == 0x62 || h.device_type == 0x72) {
      if (h.version == 0x74) return Driver::TechemMkRadio3;
      if (h.version == 0x70 || h.version == 0x95) return Driver::TechemMkRadio4;
    }
    if (h.device_type == 0x80 && p < len && (data[p] == 0x01 || data[p] == 0x11 || data[p] == 0x0F))
      return Driver::TechemFhkv3;
    return Driver::None;
  }
  if (h.tpl == TplType::None || h.tpl == TplType::Short || h.tpl == TplType::Long) {
    if (h.m_field == kQDS && h.tpl == TplType::None) return Driver::QdsWalkBy;
    if (h.m_field == kEIE && h.device_type == 0x1A) return Driver::EiSmoke;
    // BFW 240 Radio: proprietary layout behind a standard short header (per
    // the wmbusmeters driver bfw240radio). Read as data records it gives
    // wrong numbers, so it is reported as unsupported format.
    if (h.m_field == kBFW && h.device_type == 0x08) return Driver::None;
    return Driver::Oms;
  }
  return Driver::None;
}

bool expandMfct(Driver d, const uint8_t* p, size_t n, const Header&, RecordCallback cb, void* ctx) {
  if (p == nullptr || n == 0) return false;
  switch (d) {
    case Driver::TechemMkRadio3: return expandMkRadio3(p, n, cb, ctx);
    case Driver::TechemMkRadio4: return expandMkRadio4(p, n, cb, ctx);
    case Driver::TechemFhkv3: return expandFhkv3(p, n, cb, ctx);
    case Driver::DiehlIzar: return expandIzar(p, n, cb, ctx);
    default: return false;
  }
}

void expandQdsWalkBy(const QdsWalkBy& w, const uint8_t* b, RecordCallback cb, void* ctx) {
  if (!w.valid) return;
  if (w.has_total && !emit(cb, ctx, synthNumber(w.quantity, w.unit, w.exp10, w.total, 0, "total"))) return;
  Record ed = w.error_date;
  ed.name = "error_date";
  ed.flags = kRecSynthetic;
  ed.function = RecordFunction::DuringError;
  if (!emit(cb, ctx, ed)) return;
  if (w.has_due && !emit(cb, ctx, synthNumber(w.quantity, w.unit, w.exp10, w.due, 1, "due_value"))) return;
  Record dd = w.due_date;
  dd.name = "due_date";
  dd.storage = 1;
  dd.flags = kRecSynthetic;
  if (!emit(cb, ctx, dd)) return;
  if (w.has_month && !emit(cb, ctx, synthNumber(w.quantity, w.unit, w.exp10, w.month, 17, "month_value"))) return;
  Record md = w.month_date;
  md.name = "month_date";
  md.storage = 17;
  md.flags = kRecSynthetic;
  if (!emit(cb, ctx, md)) return;
  // Q water / Q heat: twelve signed 16-bit monthly differences (storage
  // 2..13 as labelled by wmbusmeters drivers qwaterv2 / qheatv2) in the unit
  // of the readings (litres, 0.1/1 kWh, 0.1/1 MJ); 0x8000 marks "no value".
  // Q caloric is not interpreted beyond the stored values.
  static const char* const kVol[] = {"volume_delta_s2",  "volume_delta_s3",  "volume_delta_s4",
                                     "volume_delta_s5",  "volume_delta_s6",  "volume_delta_s7",
                                     "volume_delta_s8",  "volume_delta_s9",  "volume_delta_s10",
                                     "volume_delta_s11", "volume_delta_s12", "volume_delta_s13"};
  static const char* const kEnergy[] = {"energy_delta_s2",  "energy_delta_s3",  "energy_delta_s4",
                                        "energy_delta_s5",  "energy_delta_s6",  "energy_delta_s7",
                                        "energy_delta_s8",  "energy_delta_s9",  "energy_delta_s10",
                                        "energy_delta_s11", "energy_delta_s12", "energy_delta_s13"};
  const bool vol = w.quantity == Quantity::Volume;
  if (!vol && w.quantity != Quantity::Energy) return;
  for (int i = 0; i < 12; ++i) {
    const uint16_t raw = le16(b + 28 + 2 * i);
    if (raw == 0x8000) continue;
    if (!emit(cb, ctx, synthNumber(w.quantity, w.unit, w.exp10, static_cast<int16_t>(raw), static_cast<uint32_t>(2 + i),
                                   vol ? kVol[i] : kEnergy[i], kRecNoPrimary)))
      return;
  }
}

ValueResult forEachValue(const uint8_t* data, size_t len, const Header& h, ValueCallback cb, void* user) {
  ValueResult res;
  res.driver = selectDriver(h, data, len);
  size_t apl = 0;
  DecodeResult why;
  if (!locateApl(data, len, h, apl, why)) {
    res.result = why;
    return res;
  }
  if (res.driver == Driver::DiehlIzar && !h.prios_plain) {
    res.result = DecodeResult::Scrambled;  // not read for other people's meters
    return res;
  }
  ValCtx c{cb, user, data + apl, &h, res.driver, 0, false, -1, false};
  if (h.tpl == TplType::Short || h.tpl == TplType::Long) {
    Value v;
    v = Value{};
    strlcpy(v.key, "tpl_status", sizeof(v.key));
    v.kind = ValueKind::Flags;
    v.quantity = Quantity::ErrorFlags;
    v.mantissa = h.status;
    tplStatusText(h.status, h.m_field == kEIE, v.text, sizeof(v.text));
    if (!deliver(c, v)) {
      res.count = c.count;
      res.result = DecodeResult::Ok;
      return res;
    }
  }
  if (h.tpl == TplType::Mfct) {
    if (!expandMfct(res.driver, data + apl, len - apl, h, recordToValue, &c)) {
      res.result = DecodeResult::UnsupportedFormat;
      res.driver = Driver::None;
      return res;
    }
    res.result = DecodeResult::Ok;
  } else if (res.driver == Driver::None) {
    res.result = DecodeResult::UnsupportedFormat;
    return res;
  } else {
    res.result = parseRecords(data + apl, len - apl, recordToValue, &c);
  }
  res.count = c.count;
  if (res.result == DecodeResult::Ok && c.count == 0) res.result = DecodeResult::NoApplicationData;
  return res;
}

}  // namespace wmbus
