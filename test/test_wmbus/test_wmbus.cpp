// Unit tests for lib/wmbus. All test vectors are SYNTHETIC (built in this
// file) except the CRC catalogue check value, which is public
// (CRC-16/EN-13757, check("123456789") = 0xC2B7, reveng CRC catalogue).
// No real third-party meter data is used, except the public decoder test
// telegrams of the wmbusmeters project (marked below).

#include <string.h>
#include <unity.h>

#include "../flash_wear_stub.h"

#include "wmbus_frame.h"
#include "wmbus_header.h"
#include "wmbus_records.h"

using namespace wmbus;

static void appendCrc(uint8_t* buf, size_t len) {
  const uint16_t c = crc16(buf, len);
  buf[len] = c >> 8;
  buf[len + 1] = c & 0xFF;
}

// Build a synthetic Frame A from CRC-less data (data[0] = L).
static size_t buildFrameA(const uint8_t* data, size_t data_len, uint8_t* out) {
  size_t o = 0, i = 0;
  memcpy(out, data, 10);
  appendCrc(out, 10);
  o = 12; i = 10;
  while (i < data_len) {
    size_t n = data_len - i > 16 ? 16 : data_len - i;
    memcpy(out + o, data + i, n);
    appendCrc(out + o, n);
    o += n + 2; i += n;
  }
  return o;
}

// Synthetic DLL: L C M(QDS) ID(12345678) VER TYPE CI=7A ACC STS CFG + payload
static size_t synthData(uint8_t* d, uint16_t cfg, size_t payload) {
  const uint16_t m = encodeManufacturer("QDS");
  uint8_t hdr[] = {0, 0x44, (uint8_t)(m & 0xFF), (uint8_t)(m >> 8), 0x78, 0x56, 0x34, 0x12, 0x01, 0x07,
                   0x7A, 0x10, 0x00, (uint8_t)(cfg & 0xFF), (uint8_t)(cfg >> 8)};
  memcpy(d, hdr, sizeof(hdr));
  for (size_t k = 0; k < payload; ++k) d[sizeof(hdr) + k] = (uint8_t)(0xA0 + k);
  const size_t len = sizeof(hdr) + payload;
  d[0] = (uint8_t)(len - 1);
  return len;
}

void test_crc_catalogue_check() {
  const char* s = "123456789";
  TEST_ASSERT_EQUAL_HEX16(0xC2B7, crc16((const uint8_t*)s, 9));
}

void test_manufacturer_qds() {
  TEST_ASSERT_EQUAL_HEX16(0x4493, encodeManufacturer("QDS"));
  char m[4];
  TEST_ASSERT_TRUE(decodeManufacturer(0x4493, m));
  TEST_ASSERT_EQUAL_STRING("QDS", m);
  TEST_ASSERT_FALSE(decodeManufacturer(0x0000, m));
}

void test_frame_a_lengths() {
  TEST_ASSERT_EQUAL(0u, rawLengthFrameA(8));
  TEST_ASSERT_EQUAL(12u, rawLengthFrameA(9));
  TEST_ASSERT_EQUAL(12u + 1 + 2, rawLengthFrameA(10));
  TEST_ASSERT_EQUAL(12u + 16 + 2, rawLengthFrameA(25));
  TEST_ASSERT_EQUAL(12u + 17 + 4, rawLengthFrameA(26));
  TEST_ASSERT_EQUAL(kMaxRawFrame, rawLengthFrameA(255));
}

void test_frame_a_roundtrip_and_header() {
  uint8_t data[256], raw[300], out[256];
  const size_t dl = synthData(data, 0x0510, 20);  // mode 5, 1 encrypted block
  const size_t rl = buildFrameA(data, dl, raw);
  TEST_ASSERT_EQUAL(rawLengthFrameA(raw[0]), rl);
  StripResult r;
  TEST_ASSERT_TRUE(stripFrameA(raw, rl, out, sizeof(out), r));
  TEST_ASSERT_EQUAL(CrcStatus::Valid, r.crc);
  TEST_ASSERT_EQUAL(dl, r.data_len);
  TEST_ASSERT_EQUAL_MEMORY(data, out, dl);

  Header h;
  TEST_ASSERT_TRUE(parseHeader(out, r.data_len, h));
  TEST_ASSERT_EQUAL_STRING("QDS", h.manufacturer);
  TEST_ASSERT_TRUE(h.c_field_known);
  TEST_ASSERT_EQUAL_STRING("12345678", h.id);
  TEST_ASSERT_EQUAL_HEX8(0x07, h.device_type);
  TEST_ASSERT_EQUAL_HEX8(0x7A, h.tpl_ci);
  TEST_ASSERT_EQUAL(5, h.security_mode);
  TEST_ASSERT_EQUAL(1, h.encrypted_blocks);
}

void test_frame_a_crc_error_detected() {
  uint8_t data[256], raw[300], out[256];
  const size_t dl = synthData(data, 0x0000, 30);
  const size_t rl = buildFrameA(data, dl, raw);
  raw[rl - 5] ^= 0x01;  // corrupt last block
  StripResult r;
  TEST_ASSERT_TRUE(stripFrameA(raw, rl, out, sizeof(out), r));
  TEST_ASSERT_EQUAL(CrcStatus::Invalid, r.crc);
  TEST_ASSERT_TRUE(r.first_block_ok);
  TEST_ASSERT_EQUAL(1, r.bad_blocks);
}

void test_frame_a_length_mismatch_rejected() {
  uint8_t data[256], raw[300], out[256];
  const size_t dl = synthData(data, 0, 10);
  const size_t rl = buildFrameA(data, dl, raw);
  StripResult r;
  TEST_ASSERT_FALSE(stripFrameA(raw, rl - 1, out, sizeof(out), r));
  TEST_ASSERT_FALSE(stripFrameA(raw, rl, out, 5, r));
}

void test_frame_b_single_block() {
  uint8_t data[256], raw[300], out[256];
  size_t dl = synthData(data, 0x0000, 12);
  // Frame B: L counts all following bytes incl. CRC
  memcpy(raw, data, dl);
  raw[0] = (uint8_t)(dl + 2 - 1);
  appendCrc(raw, dl);
  const size_t rl = dl + 2;
  TEST_ASSERT_EQUAL(rawLengthFrameB(raw[0]), rl);
  StripResult r;
  TEST_ASSERT_TRUE(stripFrameB(raw, rl, out, sizeof(out), r));
  TEST_ASSERT_EQUAL(CrcStatus::Valid, r.crc);
  TEST_ASSERT_EQUAL(dl, r.data_len);
  TEST_ASSERT_EQUAL_MEMORY(data + 1, out + 1, dl - 1);
}

void test_frame_b_two_blocks() {
  uint8_t raw[300], out[256];
  const uint8_t L = 160;
  for (size_t i = 0; i <= L; ++i) raw[i] = (uint8_t)i;
  raw[0] = L;
  appendCrc(raw, 126);
  appendCrc(raw + 128, (L + 1) - 128 - 2);
  StripResult r;
  TEST_ASSERT_TRUE(stripFrameB(raw, L + 1, out, sizeof(out), r));
  TEST_ASSERT_EQUAL(CrcStatus::Valid, r.crc);
  TEST_ASSERT_EQUAL(2, r.blocks);
  TEST_ASSERT_EQUAL((size_t)(L + 1 - 4), r.data_len);
  TEST_ASSERT_EQUAL(0u, rawLengthFrameB(128));
  TEST_ASSERT_EQUAL(0u, rawLengthFrameB(10));
}

void test_3of6_roundtrip_and_invalid() {
  uint8_t in[17], enc[32], dec[17];
  for (int i = 0; i < 17; ++i) in[i] = (uint8_t)(i * 37 + 5);
  const size_t el = encode3of6(in, 17, enc, sizeof(enc));
  TEST_ASSERT_EQUAL(encoded3of6Len(17), el);
  TEST_ASSERT_TRUE(decode3of6(enc, el, dec, 17));
  TEST_ASSERT_EQUAL_MEMORY(in, dec, 17);
  enc[0] = 0xFF;  // 111111 is not a valid code word
  TEST_ASSERT_FALSE(decode3of6(enc, el, dec, 17));
  TEST_ASSERT_FALSE(decode3of6(enc, 2, dec, 2));
}

void test_3of6_invalid_symbol_count() {
  uint8_t in[2] = {0x2C, 0x44}, enc[3];
  TEST_ASSERT_EQUAL(3u, encode3of6(in, 2, enc, sizeof(enc)));
  TEST_ASSERT_EQUAL(0u, invalid3of6Symbols(enc, 3, 4));
  uint8_t one[3] = {enc[0], enc[1], enc[2]};
  one[0] ^= 0x80;  // one bit error in symbol 1
  TEST_ASSERT_EQUAL(1u, invalid3of6Symbols(one, 3, 4));
  const uint8_t ff[3] = {0xFF, 0xFF, 0xFF};  // 111111 x4
  TEST_ASSERT_EQUAL(4u, invalid3of6Symbols(ff, 3, 4));
  TEST_ASSERT_EQUAL(4u, invalid3of6Symbols(enc, 2, 4));  // too short
}

void test_header_short_data() {
  uint8_t d[9] = {0};
  Header h;
  TEST_ASSERT_FALSE(parseHeader(d, 9, h));
  TEST_ASSERT_FALSE(parseHeader(nullptr, 20, h));
}

void test_header_ci_78_unencrypted() {
  uint8_t d[12] = {11, 0x44, 0x93, 0x44, 0x01, 0x00, 0x00, 0x00, 0x01, 0x07, 0x78, 0x00};
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, sizeof(d), h));
  TEST_ASSERT_EQUAL_STRING("00000001", h.id);
  TEST_ASSERT_EQUAL(0, h.security_mode);
}

void test_header_unknown_ci_not_guessed() {
  uint8_t d[16] = {15, 0x44, 0x93, 0x44, 0x01, 0x00, 0x00, 0x00, 0x01, 0x07, 0xA0, 1, 2, 3, 4, 5};
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, sizeof(d), h));
  TEST_ASSERT_EQUAL(-1, h.security_mode);
  TEST_ASSERT_FALSE(h.has_cfg);
}


// ---- application layer records (SYNTHETIC values, structure like a QDS water meter)
static const uint8_t kAplRecords[] = {
    0x0C, 0x13, 0x45, 0x23, 0x01, 0x00,        // volume, BCD8, litres: 12345 l
    0x4C, 0x13, 0x00, 0x10, 0x00, 0x00,        // storage 1 volume: 1000 l
    0x42, 0x6C, 0xFF, 0xFF,                    // storage 1 date: not set
    0xCC, 0x08, 0x13, 0x99, 0x00, 0x00, 0x00,  // storage 17 volume: 99 l
    0xC2, 0x08, 0x6C, 0x3F, 0x3A,              // storage 17 date type G
    0x02, 0xBB, 0x56, 0x00, 0x00,              // VIF 0x3B + VIFE: not a primary value
    0x2F, 0x2F,                                // idle filler
    0x04, 0x6D, 0x1E, 0x0A, 0x2F, 0x3A,        // date/time type F
};

static size_t synthFrameWithApl(uint8_t* d, uint16_t cfg, const uint8_t* apl, size_t n) {
  const size_t hl = synthData(d, cfg, 0);  // header incl. TPL (15 bytes)
  memcpy(d + hl, apl, n);
  d[0] = (uint8_t)(hl + n - 1);
  return hl + n;
}

void test_records_reading() {
  uint8_t d[128];
  const size_t n = synthFrameWithApl(d, 0x2000, kAplRecords, sizeof(kAplRecords));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  TEST_ASSERT_EQUAL(0, h.security_mode);
  const Reading r = decodeReading(d, n, h);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, r.result);
  TEST_ASSERT_TRUE(r.has_value);
  TEST_ASSERT_EQUAL(Quantity::Volume, r.value.quantity);
  TEST_ASSERT_TRUE(r.value.mantissa == 12345);
  TEST_ASSERT_EQUAL(-3, r.value.exp10);
  TEST_ASSERT_EQUAL_STRING("m³", r.value.unit);
  char b[24];
  formatDecimal(r.value.mantissa, r.value.exp10, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("12.345", b);
  TEST_ASSERT_TRUE(r.has_datetime);
  TEST_ASSERT_EQUAL(30, r.datetime.minute);
  TEST_ASSERT_EQUAL(10, r.datetime.hour);
  TEST_ASSERT_EQUAL(15, r.datetime.day);
  TEST_ASSERT_EQUAL(10, r.datetime.month);
  TEST_ASSERT_EQUAL(2025, r.datetime.year);
  TEST_ASSERT_EQUAL(7, r.records);  // 0C13 4C13 426C CC0813 C2086C 02BB56 046D
}

struct StorageFind { bool found; int64_t vol; uint16_t year; uint8_t month, day; };
static bool storageCb(const Record& r, void* ctx) {
  StorageFind& f = *static_cast<StorageFind*>(ctx);
  if (r.storage == 17 && r.quantity == Quantity::Volume) { f.found = true; f.vol = r.mantissa; }
  if (r.storage == 17 && r.quantity == Quantity::Date && r.date_valid) { f.year = r.year; f.month = r.month; f.day = r.day; }
  return true;
}

void test_records_storage_and_dates() {
  StorageFind f{};
  TEST_ASSERT_EQUAL(DecodeResult::Ok, parseRecords(kAplRecords, sizeof(kAplRecords), storageCb, &f));
  TEST_ASSERT_TRUE(f.found);
  TEST_ASSERT_TRUE(f.vol == 99);
  TEST_ASSERT_EQUAL(2025, f.year);
  TEST_ASSERT_EQUAL(10, f.month);
  TEST_ASSERT_EQUAL(31, f.day);
}

void test_records_encrypted_and_errors() {
  uint8_t d[128];
  size_t n = synthFrameWithApl(d, 0x0520, kAplRecords, sizeof(kAplRecords));  // mode 5, 2 blocks
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  TEST_ASSERT_EQUAL(DecodeResult::Encrypted, decodeReading(d, n, h).result);
  // truncated: cut inside the first record
  const uint8_t cut[] = {0x0C, 0x13, 0x45, 0x23};
  TEST_ASSERT_EQUAL(DecodeResult::Truncated, parseRecords(cut, sizeof(cut), nullptr, nullptr));
  // manufacturer specific data after the first record stops parsing cleanly
  const uint8_t mfct[] = {0x04, 0x13, 0x10, 0x00, 0x00, 0x00, 0x0F, 0xAA, 0xBB};
  Reading r;
  TEST_ASSERT_EQUAL(DecodeResult::Ok, parseRecords(mfct, sizeof(mfct), nullptr, nullptr));
  // invalid BCD digit -> no value
  const uint8_t badbcd[] = {0x0C, 0x13, 0x4A, 0x00, 0x00, 0x00};
  Header hh;
  (void)hh;
  (void)r;
  struct C { static bool cb(const Record& rec, void* c) { *static_cast<bool*>(c) = rec.has_value; return true; } };
  bool hv = true;
  parseRecords(badbcd, sizeof(badbcd), C::cb, &hv);
  TEST_ASSERT_FALSE(hv);
}

// A record whose DIF carries a long chain of DIFEs. From the ninth DIFE the
// storage shift (1 + 4*nd) reaches 33 bits; the parser must not shift a
// uint32_t by >= 32 (undefined behaviour) and must still find the VIF and
// decode the value that follows. Synthetic, constructed here.
void test_records_long_dife_chain() {
  uint8_t apl[1 + 9 + 1 + 4];
  size_t o = 0;
  apl[o++] = 0x84;                       // DIF: ext bit set, dfield 4 (32-bit int)
  for (int i = 0; i < 8; ++i) apl[o++] = 0x8F;  // 8 DIFEs, continuation + storage nibble
  apl[o++] = 0x0F;                       // 9th DIFE (nd == 8 -> shift 33), chain ends
  apl[o++] = 0x13;                       // VIF: volume, 10^-3 m³
  apl[o++] = 0x39; apl[o++] = 0x30; apl[o++] = 0x00; apl[o++] = 0x00;  // 12345 LE
  struct C {
    static bool cb(const Record& r, void* c) {
      int* k = static_cast<int*>(c);
      k[0]++;
      if (r.quantity == Quantity::Volume && r.mantissa == 12345 && r.data_len == 4) k[1] = 1;
      return true;
    }
  };
  int k[2] = {0, 0};
  TEST_ASSERT_EQUAL(DecodeResult::Ok, parseRecords(apl, sizeof(apl), C::cb, k));
  TEST_ASSERT_EQUAL(1, k[0]);  // exactly one record, chain fully consumed
  TEST_ASSERT_EQUAL(1, k[1]);  // value after the chain still decoded
}

void test_records_hca_and_energy() {
  const uint8_t apl[] = {0x0B, 0x6E, 0x34, 0x12, 0x00,        // HCA BCD6: 1234
                         0x04, 0x06, 0x10, 0x27, 0x00, 0x00}; // energy kWh (VIF 06: 10^3 Wh): 10000 kWh
  struct C {
    static bool cb(const Record& r, void* c) {
      int* k = static_cast<int*>(c);
      if (r.quantity == Quantity::Hca && r.mantissa == 1234) k[0] = 1;
      if (r.quantity == Quantity::Energy && r.mantissa == 10000 && r.exp10 == 0 && !strcmp(r.unit, "kWh")) k[1] = 1;
      return true;
    }
  };
  int ok[2] = {0, 0};
  TEST_ASSERT_EQUAL(DecodeResult::Ok, parseRecords(apl, sizeof(apl), C::cb, ok));
  TEST_ASSERT_EQUAL(1, ok[0]);
  TEST_ASSERT_EQUAL(1, ok[1]);
}

void test_format_decimal() {
  char b[24];
  formatDecimal(174, -3, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("0.174", b);
  formatDecimal(5, -3, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("0.005", b);
  formatDecimal(-12, -1, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("-1.2", b);
  formatDecimal(12, 2, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("1200", b);
  formatDecimal(0, 2, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("0", b);
  formatDecimal(123456, -3, b, sizeof(b)); TEST_ASSERT_EQUAL_STRING("123.456", b);
}


// ---- additional values (extras) -----------------------------------------------------

void test_extras_synthetic_records() {
  uint8_t d[128];
  const size_t n = synthFrameWithApl(d, 0x2000, kAplRecords, sizeof(kAplRecords));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  const Reading r = decodeReading(d, n, h);
  const ExtraValue& due = r.extras.v[(size_t)Extra::DueValue];
  const ExtraValue& due_d = r.extras.v[(size_t)Extra::DueDate];
  const ExtraValue& mon = r.extras.v[(size_t)Extra::MonthValue];
  const ExtraValue& mon_d = r.extras.v[(size_t)Extra::MonthDate];
  TEST_ASSERT_TRUE(due.present);
  TEST_ASSERT_EQUAL(1000, due.mantissa);
  TEST_ASSERT_EQUAL(-3, due.exp10);
  TEST_ASSERT_TRUE(due_d.present);
  TEST_ASSERT_FALSE(due_d.date_valid);  // FFFF: not set
  TEST_ASSERT_TRUE(mon.present);
  TEST_ASSERT_EQUAL(99, mon.mantissa);
  TEST_ASSERT_EQUAL(17, mon.storage);
  TEST_ASSERT_TRUE(mon_d.date_valid);
  TEST_ASSERT_EQUAL(2025, mon_d.year);
  TEST_ASSERT_EQUAL(10, mon_d.month);
  TEST_ASSERT_EQUAL(31, mon_d.day);
  // 02 BB 56: volume flow with a VIF extension is not mapped (meaning not plain flow)
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::Flow].present);
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::Volume].present);  // primary is volume
  TEST_ASSERT_TRUE(r.extras.has_status);                          // long TPL (CI 7A)
  TEST_ASSERT_EQUAL(0, r.extras.status);
  TEST_ASSERT_FALSE(r.value_from_walk_by);
}

// Public test telegrams of the wmbusmeters project (driver qwaterv2, GPL-3.0
// test data, CRC-stripped, starting with L). Used only as decoder vectors.
static size_t fromHex(const char* hex, uint8_t* out, size_t cap) {
  size_t n = 0;
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; hex[i] && hex[i + 1] && n < cap; i += 2) n++, out[n - 1] = (uint8_t)(nib(hex[i]) * 16 + nib(hex[i + 1]));
  return n;
}

void test_extras_qds_walk_by_plain() {
  // "MyQWater1A": version 0x1A water meter, CI 78, plain walk-by block.
  uint8_t d[128];
  const size_t n = fromHex(
      "49449344785634121A07780DFF5F350082720000800000C113FFFF029000003F3C192500005F33007300000000000000000000"
      "0000000000004700B100B1008600A8002F046D00135E34", d, sizeof(d));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  const Reading r = decodeReading(d, n, h);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, r.result);
  TEST_ASSERT_TRUE(r.has_value);
  TEST_ASSERT_TRUE(r.value_from_walk_by);
  TEST_ASSERT_TRUE(r.value.mantissa == 9002);  // 9.002 m³
  TEST_ASSERT_EQUAL(-3, r.value.exp10);
  const ExtraValue& due = r.extras.v[(size_t)Extra::DueValue];
  const ExtraValue& due_d = r.extras.v[(size_t)Extra::DueDate];
  const ExtraValue& mon = r.extras.v[(size_t)Extra::MonthValue];
  const ExtraValue& mon_d = r.extras.v[(size_t)Extra::MonthDate];
  TEST_ASSERT_EQUAL(2519, due.mantissa);  // 2.519 m³
  TEST_ASSERT_TRUE(due_d.date_valid);
  TEST_ASSERT_EQUAL(2025, due_d.year);
  TEST_ASSERT_EQUAL(12, due_d.month);
  TEST_ASSERT_EQUAL(31, due_d.day);
  TEST_ASSERT_EQUAL(7300, mon.mantissa);  // 7.3 m³
  TEST_ASSERT_EQUAL(2026, mon_d.year);
  TEST_ASSERT_EQUAL(3, mon_d.month);
  TEST_ASSERT_EQUAL(31, mon_d.day);
  TEST_ASSERT_TRUE(r.extras.v[(size_t)Extra::ErrorDate].present);
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::ErrorDate].date_valid);
  TEST_ASSERT_FALSE(r.extras.has_status);  // CI 78: no TPL status byte
  TEST_ASSERT_TRUE(r.has_datetime);
}

void test_extras_qds_standard_7a() {
  // "QQ4": CI 7A telegram with standard records.
  uint8_t d[96];
  const size_t n = fromHex(
      "39449344893111601a077a580000200c13200300004c1300000000426cffffcc081334000000c2086c3f3502BB560000326cffff046d13173136",
      d, sizeof(d));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  const Reading r = decodeReading(d, n, h);
  TEST_ASSERT_TRUE(r.has_value);
  TEST_ASSERT_FALSE(r.value_from_walk_by);
  TEST_ASSERT_TRUE(r.value.mantissa == 320);  // 0.32 m³
  TEST_ASSERT_EQUAL(34, r.extras.v[(size_t)Extra::MonthValue].mantissa);
  TEST_ASSERT_EQUAL(2025, r.extras.v[(size_t)Extra::MonthDate].year);
  TEST_ASSERT_EQUAL(5, r.extras.v[(size_t)Extra::MonthDate].month);
  TEST_ASSERT_EQUAL(31, r.extras.v[(size_t)Extra::MonthDate].day);
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::DueDate].date_valid);
  TEST_ASSERT_TRUE(r.extras.v[(size_t)Extra::ErrorDate].present);
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::ErrorDate].date_valid);
  TEST_ASSERT_TRUE(r.extras.has_status);
}

void test_extras_qds_walk_by_encrypted() {
  // "AESTest": synthetic encrypted walk-by block (header byte 4 = 0x35).
  uint8_t d[128];
  const size_t n = fromHex(
      "49449344016135141907780DFF5F350082C100353E44AAFEDB237BDBA569404984A09F6DD12E32C2F03DD335E259DD446711256309"
      "CC4E894B4C7D8CC427C7491B94FF05046D160A4F38", d, sizeof(d));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(d, n, h));
  const Reading r = decodeReading(d, n, h);
  TEST_ASSERT_TRUE(r.walk_by_encrypted);
  TEST_ASSERT_FALSE(r.has_value);
  TEST_ASSERT_EQUAL(DecodeResult::Encrypted, r.result);
  TEST_ASSERT_FALSE(r.extras.v[(size_t)Extra::MonthValue].present);
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_crc_catalogue_check);
  RUN_TEST(test_manufacturer_qds);
  RUN_TEST(test_frame_a_lengths);
  RUN_TEST(test_frame_a_roundtrip_and_header);
  RUN_TEST(test_frame_a_crc_error_detected);
  RUN_TEST(test_frame_a_length_mismatch_rejected);
  RUN_TEST(test_frame_b_single_block);
  RUN_TEST(test_frame_b_two_blocks);
  RUN_TEST(test_3of6_roundtrip_and_invalid);
  RUN_TEST(test_3of6_invalid_symbol_count);
  RUN_TEST(test_header_short_data);
  RUN_TEST(test_header_ci_78_unencrypted);
  RUN_TEST(test_header_unknown_ci_not_guessed);
  RUN_TEST(test_records_reading);
  RUN_TEST(test_records_storage_and_dates);
  RUN_TEST(test_records_encrypted_and_errors);
  RUN_TEST(test_records_long_dife_chain);
  RUN_TEST(test_records_hca_and_energy);
  RUN_TEST(test_format_decimal);
  RUN_TEST(test_extras_synthetic_records);
  RUN_TEST(test_extras_qds_walk_by_plain);
  RUN_TEST(test_extras_qds_standard_7a);
  RUN_TEST(test_extras_qds_walk_by_encrypted);
  UNITY_END();
}

#ifdef ARDUINO
#include <Arduino.h>
void setup() {
  delay(2000);
  runAll();
}
void loop() {}
#else
int main() {
  runAll();
  return 0;
}
#endif
