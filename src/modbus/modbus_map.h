#pragma once
// Modbus TCP: register map and protocol handling (D68). Header only and free
// of Arduino and lwIP, so test/test_modbus can check it on the device.
//
// Register map (input registers, function 04; the same values are readable
// as holding registers, function 03; nothing is writable):
//   measuring point in slot n (1..kMaxSlots): addresses (n-1)*100 .. +99,
//     i.e. 30001.. for slot 1, 30101.. for slot 2 (one-based "3xxxx" notation)
//   system block: addresses 9000..9099 (39001..)
// Every 32-bit value occupies two registers; word order configurable
// (high word first = Modbus convention, default). Missing values: float NaN,
// Int16 -32768, UInt32 0xFFFFFFFF. Reserved registers inside a block read 0.

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace modbus {

constexpr uint16_t kMaxSlots = 16;
constexpr uint16_t kSlotStride = 100;
constexpr uint16_t kSystemBase = 9000;
constexpr uint16_t kSystemSize = 100;
constexpr uint16_t kLayoutVersion = 1;
constexpr uint16_t kMaxReadQty = 125;   // Modbus limit for function 03/04
constexpr float kTestPattern = 1234.5f;  // system block: checks the word order
constexpr int16_t kNoInt16 = -32768;
constexpr uint32_t kNoUInt32 = 0xFFFFFFFFu;

// Status bits of a measuring point (register offset 11).
enum : uint16_t {
  kStUsed = 1u << 0,         // slot holds a measuring point
  kStValue = 1u << 1,        // a reading exists
  kStFresh = 1u << 2,        // ... received since the last restart (not restored from flash)
  kStStale = 1u << 3,        // no telegram for longer than the configured limit (or never)
  kStKeyMissing = 1u << 4,   // telegram encrypted, no key stored
  kStDecodeError = 1u << 5,  // telegram not decodable (format, truncated, ...)
  kStBattery = 1u << 6,      // meter reports a battery warning
  kStMeterError = 1u << 7,   // status byte of the meter: error
  kStDayPartial = 1u << 8,   // daily consumption covers less or more than the day
  kStChanged = 1u << 9,      // meter change recorded (reading = point, D67)
};
// System status bits (system block offset 8).
enum : uint16_t {
  kSysRadio = 1u << 0,      // radio receives
  kSysTime = 1u << 1,       // clock synchronised (daily values possible)
  kSysHistory = 1u << 2,    // daily values are recorded (log medium)
  kSysWifi = 1u << 3,       // connected to the home WLAN
  kSysLowFirst = 1u << 4,   // 32-bit values: low word first
};

// Unit of the reading (register offset 15). Float registers are normalised:
// energy kWh, volume m3, power kW, flow m3/h, temperature degC, difference K.
enum : uint16_t { kUnitUnknown = 0, kUnitM3 = 1, kUnitKWh = 2, kUnitHca = 3, kUnitKg = 4 };

// Values of one measuring point, already normalised (NaN = not available).
// Kept separate from the encoding so another protocol (BACnet/IP) could use
// the same values later.
struct PointValues {
  bool used = false;
  char point[9] = {0};
  char meter_id[9] = {0};
  char name[25] = {0};
  uint16_t status = 0;        // without kStStale (computed at read time)
  float reading = NAN;
  int32_t reading_i = 0;      // reading x 10^-scale (exact for the meter's own resolution)
  int16_t reading_scale = 0;
  bool reading_i_ok = false;
  uint16_t unit = kUnitUnknown;
  float today = NAN, yesterday = NAN;
  float power = NAN, flow = NAN, t_flow = NAN, t_return = NAN, t_diff = NAN, volume = NAN;
  float due_value = NAN, month_value = NAN;
  int16_t rssi = kNoInt16;
  bool seen = false;          // a telegram arrived since the restart
  uint32_t last_ms = 0;       // uptime of the newest telegram (seen = true)
  int64_t value_utc_ms = 0;   // reception time of a restored reading (0 = unknown)
  uint32_t telegrams = 0;
  uint16_t dev_type = 0xFFFF;  // wM-Bus device type (medium), 0xFFFF = unknown
  uint16_t manufacturer = 0;   // wM-Bus manufacturer code (M field)
  uint32_t meter_no = kNoUInt32;
};

struct SystemValues {
  uint16_t used_slots = 0;
  uint32_t uptime_s = 0;
  uint32_t unix_time = 0;  // 0 = clock not synchronised
  uint16_t status = 0;
  uint32_t own_telegrams = 0;
  uint16_t fw[3] = {0, 0, 0};
  uint16_t radio_state = 0;  // 0 idle/stopped, 1 receiving, 2 error
};

// Register kinds of the layout.
enum class Kind : uint8_t { F32, I32, U32, I16, U16 };

struct Field {
  uint8_t offset;
  Kind kind;
  const char* key;    // API / JSON
  const char* name;   // German label (web UI, documentation)
  const char* unit;   // "" for none
};

// Layout of one measuring point block (offsets within the 100 registers).
// Offsets 0..13 follow the user's example map (D68).
constexpr Field kPointFields[] = {
    {0, Kind::F32, "reading", "Zählerstand", "*"},
    {2, Kind::F32, "today", "Verbrauch heute", "*"},
    {4, Kind::F32, "power", "Momentanleistung", "kW"},
    {6, Kind::F32, "t_flow", "Vorlauftemperatur", "°C"},
    {8, Kind::F32, "t_return", "Rücklauftemperatur", "°C"},
    {10, Kind::I16, "rssi", "Signalstärke (RSSI)", "dBm"},
    {11, Kind::U16, "status", "Status (Bitfeld)", ""},
    {12, Kind::U32, "age", "Alter des Messwertes", "s"},
    {14, Kind::U16, "dev_type", "Gerätetyp (Medium)", ""},
    {15, Kind::U16, "unit", "Einheit des Zählerstands", ""},
    {16, Kind::U32, "meter_no", "Zählernummer", ""},
    {18, Kind::U32, "telegrams", "Telegramme seit Neustart", ""},
    {20, Kind::I32, "reading_i", "Zählerstand ganzzahlig", ""},
    {22, Kind::I16, "reading_scale", "Zehnerexponent dazu", ""},
    {23, Kind::U16, "manufacturer", "Herstellercode", ""},
    {24, Kind::F32, "flow", "Durchfluss", "m³/h"},
    {26, Kind::F32, "yesterday", "Verbrauch gestern", "*"},
    {28, Kind::F32, "volume", "Volumen (Wärmezähler)", "m³"},
    {30, Kind::F32, "t_diff", "Temperaturdifferenz", "K"},
    {32, Kind::F32, "due_value", "Stichtagswert", "*"},
    {34, Kind::F32, "month_value", "Monatswert", "*"},
};
constexpr size_t kPointFieldCount = sizeof(kPointFields) / sizeof(kPointFields[0]);

constexpr Field kSystemFields[] = {
    {0, Kind::U16, "layout_version", "Version des Registerplans", ""},
    {1, Kind::U16, "used_slots", "Belegte Messstellen", ""},
    {2, Kind::U16, "max_slots", "Messstellen höchstens", ""},
    {3, Kind::U16, "slot_stride", "Abstand der Blöcke", ""},
    {4, Kind::U32, "uptime", "Betriebszeit", "s"},
    {6, Kind::U32, "unix_time", "Uhrzeit (Unix, UTC)", "s"},
    {8, Kind::U16, "status", "Systemstatus (Bitfeld)", ""},
    {9, Kind::U32, "own_telegrams", "Eigene Telegramme", ""},
    {11, Kind::U16, "fw_major", "Firmware Hauptversion", ""},
    {12, Kind::U16, "fw_minor", "Firmware Nebenversion", ""},
    {13, Kind::U16, "fw_patch", "Firmware Patch", ""},
    {14, Kind::U16, "radio_state", "Funk (0 aus, 1 Empfang, 2 Fehler)", ""},
    {16, Kind::F32, "test_float", "Testwert 1234,5 (Wortfolge)", ""},
};
constexpr size_t kSystemFieldCount = sizeof(kSystemFields) / sizeof(kSystemFields[0]);

// ---- encoding -----------------------------------------------------------------
inline uint32_t floatBits(float f) {
  uint32_t u;
  memcpy(&u, &f, 4);
  if (isnan(f)) u = 0x7FC00000u;  // one canonical quiet NaN
  return u;
}
// Register `half` (0 = first, 1 = second) of a 32-bit value.
inline uint16_t word32(uint32_t v, uint8_t half, bool low_first) {
  const bool high = (half == 0) != low_first;
  return static_cast<uint16_t>(high ? v >> 16 : v & 0xFFFF);
}

// Age of the reading in seconds at uptime `now_ms` (UTC time `now_utc_ms`
// for restored readings; 0 = clock unknown).
inline uint32_t ageSeconds(const PointValues& p, uint32_t now_ms, int64_t now_utc_ms) {
  if (p.seen) return (now_ms - p.last_ms) / 1000u;
  if (p.value_utc_ms > 0 && now_utc_ms >= p.value_utc_ms) {
    const int64_t s = (now_utc_ms - p.value_utc_ms) / 1000;
    return s >= static_cast<int64_t>(kNoUInt32) ? kNoUInt32 - 1 : static_cast<uint32_t>(s);
  }
  return kNoUInt32;
}

inline uint16_t statusAt(const PointValues& p, uint32_t age_s, uint32_t stale_s) {
  if (!p.used) return 0;
  uint16_t s = p.status;
  if (age_s == kNoUInt32 || age_s > stale_s) s |= kStStale;
  return s;
}

// 32-bit raw value of a field of a measuring point (16-bit fields: low half).
inline uint32_t pointRaw(const PointValues& p, const char* key, uint32_t age_s, uint32_t stale_s) {
  const bool u = p.used;
  auto f = [&](float v) { return floatBits(u ? v : NAN); };
  if (!strcmp(key, "reading")) return f(p.reading);
  if (!strcmp(key, "today")) return f(p.today);
  if (!strcmp(key, "power")) return f(p.power);
  if (!strcmp(key, "t_flow")) return f(p.t_flow);
  if (!strcmp(key, "t_return")) return f(p.t_return);
  if (!strcmp(key, "rssi")) return static_cast<uint16_t>(u ? p.rssi : kNoInt16);
  if (!strcmp(key, "status")) return statusAt(p, age_s, stale_s);
  if (!strcmp(key, "age")) return u ? age_s : kNoUInt32;
  if (!strcmp(key, "dev_type")) return u ? p.dev_type : 0xFFFF;
  if (!strcmp(key, "unit")) return u ? p.unit : kUnitUnknown;
  if (!strcmp(key, "meter_no")) return u ? p.meter_no : kNoUInt32;
  if (!strcmp(key, "telegrams")) return u ? p.telegrams : 0;
  if (!strcmp(key, "reading_i")) return static_cast<uint32_t>(u && p.reading_i_ok ? p.reading_i : INT32_MIN);
  if (!strcmp(key, "reading_scale")) return static_cast<uint16_t>(u && p.reading_i_ok ? p.reading_scale : 0);
  if (!strcmp(key, "manufacturer")) return u ? p.manufacturer : 0;
  if (!strcmp(key, "flow")) return f(p.flow);
  if (!strcmp(key, "yesterday")) return f(p.yesterday);
  if (!strcmp(key, "volume")) return f(p.volume);
  if (!strcmp(key, "t_diff")) return f(p.t_diff);
  if (!strcmp(key, "due_value")) return f(p.due_value);
  if (!strcmp(key, "month_value")) return f(p.month_value);
  return 0;
}

inline uint32_t systemRaw(const SystemValues& s, const char* key, bool low_first) {
  if (!strcmp(key, "layout_version")) return kLayoutVersion;
  if (!strcmp(key, "used_slots")) return s.used_slots;
  if (!strcmp(key, "max_slots")) return kMaxSlots;
  if (!strcmp(key, "slot_stride")) return kSlotStride;
  if (!strcmp(key, "uptime")) return s.uptime_s;
  if (!strcmp(key, "unix_time")) return s.unix_time;
  if (!strcmp(key, "status")) return s.status | (low_first ? kSysLowFirst : 0);
  if (!strcmp(key, "own_telegrams")) return s.own_telegrams;
  if (!strcmp(key, "fw_major")) return s.fw[0];
  if (!strcmp(key, "fw_minor")) return s.fw[1];
  if (!strcmp(key, "fw_patch")) return s.fw[2];
  if (!strcmp(key, "radio_state")) return s.radio_state;
  if (!strcmp(key, "test_float")) return floatBits(kTestPattern);
  return 0;
}

inline bool is32(Kind k) { return k == Kind::F32 || k == Kind::I32 || k == Kind::U32; }

// Register at offset `off` of a block with the given fields.
template <size_t N, typename RawFn>
uint16_t blockRegister(const Field (&fields)[N], uint16_t off, bool low_first, RawFn raw) {
  for (const Field& f : fields) {
    if (off == f.offset) return is32(f.kind) ? word32(raw(f.key), 0, low_first) : static_cast<uint16_t>(raw(f.key));
    if (is32(f.kind) && off == f.offset + 1) return word32(raw(f.key), 1, low_first);
  }
  return 0;  // reserved
}

// Register source: slot values (index 0 = slot 1), system values, time.
struct Image {
  const PointValues* slots = nullptr;  // kMaxSlots entries
  SystemValues sys;
  bool low_first = false;
  uint32_t now_ms = 0;
  int64_t now_utc_ms = 0;
  uint32_t stale_s = 3600;
};

inline bool validAddress(uint16_t a) {
  return a < kMaxSlots * kSlotStride || (a >= kSystemBase && a < kSystemBase + kSystemSize);
}

inline uint16_t readRegister(const Image& im, uint16_t addr) {
  if (addr >= kSystemBase) {
    return blockRegister(kSystemFields, static_cast<uint16_t>(addr - kSystemBase), im.low_first,
                         [&](const char* k) { return systemRaw(im.sys, k, im.low_first); });
  }
  const PointValues& p = im.slots[addr / kSlotStride];
  const uint32_t age = ageSeconds(p, im.now_ms, im.now_utc_ms);
  return blockRegister(kPointFields, static_cast<uint16_t>(addr % kSlotStride), im.low_first,
                       [&](const char* k) { return pointRaw(p, k, age, im.stale_s); });
}

// ---- protocol (Modbus TCP, MBAP header + PDU) ------------------------------------
constexpr size_t kMbapLen = 7;
constexpr size_t kMaxAdu = 260;

enum : uint8_t { kExIllegalFunction = 1, kExIllegalAddress = 2, kExIllegalValue = 3 };

struct Identity {
  const char* vendor = "wMBusScope";
  const char* product = "";   // board profile
  const char* revision = "";  // firmware version
};

struct Counters {
  uint32_t requests = 0;
  uint32_t exceptions = 0;
};

// Length of the complete ADU at the start of buf, 0 if more bytes are
// needed, -1 if the header is invalid (close the connection).
inline int aduLength(const uint8_t* buf, size_t n) {
  if (n < kMbapLen) return 0;
  const uint16_t proto = static_cast<uint16_t>(buf[2] << 8 | buf[3]);
  const uint16_t len = static_cast<uint16_t>(buf[4] << 8 | buf[5]);  // unit id + PDU
  if (proto != 0 || len < 2 || len > kMaxAdu - 6) return -1;
  const size_t total = 6u + len;
  return n >= total ? static_cast<int>(total) : 0;
}

// Handles one complete request ADU (req, req_len from aduLength), writes the
// response ADU to out (kMaxAdu bytes). Returns the response length.
inline size_t handle(const uint8_t* req, size_t req_len, const Image& im, const Identity& id, uint8_t* out,
                     Counters* cnt = nullptr) {
  const uint8_t* pdu = req + kMbapLen;
  const size_t pdu_len = req_len - kMbapLen;
  const uint8_t fc = pdu[0];
  memcpy(out, req, kMbapLen);  // transaction id, protocol id, (length), unit id echoed
  uint8_t* o = out + kMbapLen;
  size_t olen = 0;
  if (cnt) cnt->requests++;
  auto exception = [&](uint8_t code) {
    o[0] = static_cast<uint8_t>(fc | 0x80);
    o[1] = code;
    olen = 2;
    if (cnt) cnt->exceptions++;
  };
  if (fc == 3 || fc == 4) {
    if (pdu_len != 5) {
      exception(kExIllegalValue);
    } else {
      const uint16_t start = static_cast<uint16_t>(pdu[1] << 8 | pdu[2]);
      const uint16_t qty = static_cast<uint16_t>(pdu[3] << 8 | pdu[4]);
      if (qty < 1 || qty > kMaxReadQty) {
        exception(kExIllegalValue);
      } else {
        bool ok = true;
        for (uint32_t a = start; a < static_cast<uint32_t>(start) + qty; ++a)
          ok = ok && a <= 0xFFFF && validAddress(static_cast<uint16_t>(a));
        if (!ok) {
          exception(kExIllegalAddress);
        } else {
          o[0] = fc;
          o[1] = static_cast<uint8_t>(qty * 2);
          for (uint16_t i = 0; i < qty; ++i) {
            const uint16_t r = readRegister(im, static_cast<uint16_t>(start + i));
            o[2 + 2 * i] = static_cast<uint8_t>(r >> 8);
            o[3 + 2 * i] = static_cast<uint8_t>(r & 0xFF);
          }
          olen = 2u + qty * 2u;
        }
      }
    }
  } else if (fc == 0x2B && pdu_len >= 4 && pdu[1] == 0x0E) {
    // Read Device Identification: basic objects 0..2 (stream 01 or single 04).
    const uint8_t code = pdu[2];
    uint8_t obj = pdu[3];
    if (code != 1 && code != 4) {
      exception(kExIllegalValue);
    } else if (obj > 2) {
      if (code == 4) exception(kExIllegalAddress);
      else obj = 0;  // stream access: restart at the first object
    }
    if (!olen) {
      const char* vals[3] = {id.vendor, id.product, id.revision};
      o[0] = 0x2B;
      o[1] = 0x0E;
      o[2] = code;
      o[3] = 0x01;  // conformity level: basic, stream access
      o[4] = 0x00;  // no more follows
      o[5] = 0x00;  // next object id
      size_t k = 7;
      uint8_t n = 0;
      for (uint8_t i = obj; i <= 2; ++i) {
        const size_t l = strlen(vals[i]) > 60 ? 60 : strlen(vals[i]);
        o[k++] = i;
        o[k++] = static_cast<uint8_t>(l);
        memcpy(o + k, vals[i], l);
        k += l;
        ++n;
        if (code == 4) break;
      }
      o[6] = n;
      olen = k;
    }
  } else {
    exception(kExIllegalFunction);  // read-only: no writes, no coils
  }
  const uint16_t len = static_cast<uint16_t>(olen + 1);
  out[4] = static_cast<uint8_t>(len >> 8);
  out[5] = static_cast<uint8_t>(len & 0xFF);
  return kMbapLen + olen;
}

// ---- normalisation ------------------------------------------------------------------
// Factor to the normalised unit and the unit code of a reading ("m³", "kWh",
// "MJ", "HCA", "kg"). Returns false for units that are not normalised (the
// value is passed on unchanged with kUnitUnknown).
inline bool normaliseReading(const char* unit, double& factor, uint16_t& code) {
  factor = 1;
  if (!strcmp(unit, "m³") || !strcmp(unit, "m3")) { code = kUnitM3; return true; }
  if (!strcmp(unit, "kWh")) { code = kUnitKWh; return true; }
  if (!strcmp(unit, "MWh")) { code = kUnitKWh; factor = 1000; return true; }
  if (!strcmp(unit, "Wh")) { code = kUnitKWh; factor = 0.001; return true; }
  if (!strcmp(unit, "MJ")) { code = kUnitKWh; factor = 1 / 3.6; return true; }
  if (!strcmp(unit, "GJ")) { code = kUnitKWh; factor = 1000 / 3.6; return true; }
  if (!strcmp(unit, "HCA")) { code = kUnitHca; return true; }
  if (!strcmp(unit, "kg")) { code = kUnitKg; return true; }
  if (!strcmp(unit, "l")) { code = kUnitM3; factor = 0.001; return true; }
  code = kUnitUnknown;
  return false;
}
// Power to kW, flow to m3/h; temperatures and K unchanged. NaN if the unit
// does not fit.
inline double normalisePower(const char* unit, double v) {
  if (!strcmp(unit, "kW")) return v;
  if (!strcmp(unit, "W")) return v / 1000;
  if (!strcmp(unit, "MW")) return v * 1000;
  if (!strcmp(unit, "J/h")) return v / 3.6e6;
  return NAN;
}
inline double normaliseFlow(const char* unit, double v) {
  if (!strcmp(unit, "m³/h")) return v;
  if (!strcmp(unit, "m³/min")) return v * 60;
  if (!strcmp(unit, "m³/s")) return v * 3600;
  if (!strcmp(unit, "l/h")) return v / 1000;
  return NAN;
}

// mantissa x 10^exp10 (unit factor applied) as Int32 x 10^scale. Keeps the
// meter's resolution (scale = exp10) when no factor applies and it fits;
// otherwise the finest decimal scale >= -6 that fits. False if out of range.
inline bool scaledInt(int64_t mantissa, int8_t exp10, double factor, int32_t& out, int16_t& scale) {
  if (factor == 1) {
    int64_t m = mantissa;
    int e = exp10;
    while (e > 0 && m <= INT32_MAX / 10 && m >= INT32_MIN / 10) {  // positive exponent: plain integer if it fits
      m *= 10;
      --e;
    }
    while (m > INT32_MAX || m < INT32_MIN) {  // too many digits: drop resolution
      m /= 10;
      ++e;
    }
    if (e < -32768 || e > 32767) return false;
    out = static_cast<int32_t>(m);
    scale = static_cast<int16_t>(e);
    return true;
  }
  const double v = static_cast<double>(mantissa) * pow(10.0, exp10) * factor;
  for (int e = -6; e <= 9; ++e) {
    const double s = v / pow(10.0, e);
    if (s <= INT32_MAX && s >= INT32_MIN) {
      out = static_cast<int32_t>(llround(s));
      scale = static_cast<int16_t>(e);
      return true;
    }
  }
  return false;
}

// "12345678" -> 12345678; non-decimal ids (hex digits) -> kNoUInt32.
inline uint32_t meterNumber(const char* id) {
  uint32_t v = 0;
  if (!id || !*id) return kNoUInt32;
  for (const char* p = id; *p; ++p) {
    if (*p < '0' || *p > '9') return kNoUInt32;
    v = v * 10 + static_cast<uint32_t>(*p - '0');
  }
  return v;
}

}  // namespace modbus
