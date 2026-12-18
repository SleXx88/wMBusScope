// Reference test of identification, decryption and decoding against the
// public test telegrams of the wmbusmeters project (ref_vectors.h, generated
// by tools/gen_catalog.py). Runs on the board (pio test -f test_catalog).
//
// For every vector:
//  * the header triple must resolve to the family the vector belongs to,
//  * with a (published TEST) key, mode 5 / QUNDIS walk-by must decrypt,
//  * decoding must not fail with an internal error, and the primary value
//    is compared with the value wmbusmeters prints (total_m3, total_kwh,
//    current_hca ...). Mismatches of the generic decoder are reported (they
//    can be naming differences), mismatches of MeterScope's own drivers fail.
//
// The per-family summary lines ("REF ...") are parsed by
// tools/reftest_results.py into tools/catalog/reftest_results.json.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "../flash_wear_stub.h"

#include "wmbus_catalog.h"
#include "wmbus_crypto.h"
#include "wmbus_frame.h"
#include "wmbus_header.h"
#include "wmbus_records.h"
#include "wmbus_values.h"

#include "flag_vectors.h"
#include "ref_vectors.h"

using namespace wmbus;

static size_t hexToBytes(const char* hex, uint8_t* out, size_t cap) {
  size_t n = 0;
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  while (hex[0] && hex[1] && n < cap) {
    const int a = nib(hex[0]), b = nib(hex[1]);
    if (a < 0 || b < 0) break;
    out[n++] = static_cast<uint8_t>((a << 4) | b);
    hex += 2;
  }
  return n;
}

static double toDouble(int64_t m, int8_t e) {
  double v = static_cast<double>(m);
  for (int i = 0; i < e; ++i) v *= 10.0;
  for (int i = 0; i > e; --i) v /= 10.0;
  return v;
}

static int familyIndex(const char* id) {
  for (size_t i = 0; i < familyCount(); ++i)
    if (!strcmp(familyAt(i).id, id)) return static_cast<int>(i);
  return -1;
}

static bool tripleInFamily(int fam, uint16_t m, uint8_t v, uint8_t t) {
  for (size_t i = 0; i < modelCount(); ++i) {
    const ModelRow& r = modelAt(i);
    if (r.family == fam && r.m == m && r.type == t && (r.version_any || r.version == v)) return true;
  }
  return false;
}

struct FamStat {
  uint16_t vectors, ident, ident_foreign, decrypt_ok, decrypt_fail, compared, passed, decoded, values, skipped_enc,
      wired, simulated, other_quantity, compact, inner;
};
static FamStat g_stat[200];
static uint32_t g_own_driver_fail = 0, g_ident_fail = 0, g_total_values = 0;

static bool countValue(const Value&, void* ctx) {
  ++*static_cast<uint32_t*>(ctx);
  return true;
}

void test_aes_fips197() {
  // FIPS-197 appendix C.1
  const uint8_t key[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                           0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
  const uint8_t pt[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                          0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
  const uint8_t ct[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                          0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
  Aes128 c;
  aesExpandKey(c, key);
  uint8_t out[16];
  aesEncryptBlock(c, pt, out);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(ct, out, 16);
  aesDecryptBlock(c, ct, out);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(pt, out, 16);
}

void test_catalog_basics() {
  TEST_ASSERT_TRUE(manufacturerCount() > 1500);
  TEST_ASSERT_EQUAL_STRING("Techem", manufacturerName(0x5068));
  TEST_ASSERT_NOT_NULL(manufacturerName(encodeManufacturer("QDS")));
  TEST_ASSERT_NULL(manufacturerName(0x0000));
  // Own reference meter: QUNDIS Q water 5.5, version 0x1A, type 0x07.
  Identification id = identify(encodeManufacturer("QDS"), 0x1A, 0x07);
  TEST_ASSERT_EQUAL(Certainty::Identified, id.certainty);
  TEST_ASSERT_EQUAL_STRING("qwaterv2", familyAt(id.family).id);
  TEST_ASSERT_EQUAL(6, id.level);
  TEST_ASSERT_EQUAL(DeviceClass::Water, id.cls);
  // Ei Electronics smoke detector (EIE, 0x0C, 0x1A).
  id = identify(encodeManufacturer("EIE"), 0x0C, 0x1A);
  TEST_ASSERT_EQUAL_STRING("ei6500", familyAt(id.family).id);
  TEST_ASSERT_EQUAL(DeviceClass::SmokeDetector, id.cls);
  // Unknown version: class from medium only.
  id = identify(encodeManufacturer("QDS"), 0x7E, 0x1A);
  TEST_ASSERT_EQUAL(Certainty::None, id.certainty);
  TEST_ASSERT_EQUAL(DeviceClass::SmokeDetector, id.cls);
  TEST_ASSERT_EQUAL(2, id.level);
  // Techem specific medium codes
  TEST_ASSERT_EQUAL(DeviceClass::ColdWater, classFromMedium(0x5068, 0x72));
  TEST_ASSERT_EQUAL_STRING("radio_converter_meter_side", deviceTypeName(0x37));
}

// Every manufacturer code is valid and sorted (binary search), every
// detection triple of the catalog leads back to its own family with a known
// manufacturer name.
void test_catalog_all_triples() {
  uint16_t prev = 0;
  for (size_t i = 0; i < manufacturerCount(); ++i) {
    uint16_t m;
    const char* name;
    manufacturerAt(i, m, name);
    char code[4];
    TEST_ASSERT_TRUE(decodeManufacturer(m, code));
    TEST_ASSERT_TRUE(i == 0 || m > prev);
    TEST_ASSERT_TRUE(name != nullptr && name[0] != 0);
    TEST_ASSERT_EQUAL_PTR(name, manufacturerName(m));
    prev = m;
  }
  for (size_t i = 0; i < modelCount(); ++i) {
    const ModelRow& row = modelAt(i);
    TEST_ASSERT_NOT_NULL_MESSAGE(manufacturerName(row.m), familyAt(row.family).id);
    const Identification id = identify(row.m, row.version, row.type);
    TEST_ASSERT_EQUAL_MESSAGE(row.family, id.family, familyAt(row.family).id);
    TEST_ASSERT_EQUAL(row.version_any ? Certainty::Suspected : Certainty::Identified, id.certainty);
    TEST_ASSERT_EQUAL(1, id.candidates);
  }
  // Newer FLAG ids (DLMS directory supplement) and renamed holders.
  TEST_ASSERT_NOT_NULL(manufacturerName(encodeManufacturer("PWG")));
  TEST_ASSERT_NOT_NULL(strstr(manufacturerName(encodeManufacturer("LUG")), "Landis+Gyr"));
  const Identification x = identify(encodeManufacturer("XEE"), 0x02, 0x37);
  TEST_ASSERT_EQUAL_STRING("xeeny", familyAt(x.family).id);
}

// ELL AES-128-CTR with a real Kamstrup Multical 21 telegram and the public
// test key of the wmbusmeters test suite (tests/test_aes.sh,
// simulations/serial_aes.msg): the payload CRC must match after decryption.
void test_ell_aes_ctr() {
  static const char* kTel = "2A442D2C998734761B168D2091D37CAC21E1D68CDAFFCD3DC452BD802913FF7B1706CA9E355D6C2701CC24";
  uint8_t buf[64], orig[64], key[16];
  const size_t len = hexToBytes(kTel, buf, sizeof(buf));
  memcpy(orig, buf, len);
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_TRUE(h.has_ell && h.ell_encrypted);
  TEST_ASSERT_EQUAL(1, h.ell_enc);
  TEST_ASSERT_EQUAL(Security::Encrypted, securityOf(buf, len, h));
  // Wrong key: failure reported, telegram left unchanged.
  hexToBytes("28F64A24988064A079AA2C807D6102AF", key, 16);
  TEST_ASSERT_EQUAL(Security::DecryptFailed, decryptTelegram(buf, len, h, key));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(orig, buf, len);
  hexToBytes("28F64A24988064A079AA2C807D6102AE", key, 16);
  TEST_ASSERT_EQUAL(Security::Decrypted, decryptTelegram(buf, len, h, key));
  TEST_ASSERT_TRUE(h.decrypted);
  TEST_ASSERT_TRUE(h.has_tpl_ci);
  printf("ELL decrypted, inner CI %02X%c", h.tpl_ci, 10);
  // wmbusmeters prints total_m3 6.408 for this telegram.
  const Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL(Quantity::Volume, rd.value.quantity);
  TEST_ASSERT_EQUAL_INT32(6408, static_cast<int32_t>(rd.value.mantissa));
  TEST_ASSERT_EQUAL_INT8(-3, rd.value.exp10);
}

// Meters behind a radio converter and values with a neutral combinable VIFE
// (wmbusmeters driver test telegrams, public).
void test_inner_identity_and_neutral_vife() {
  uint8_t buf[160];
  Header h;
  // Gas meter (elster driver): link layer ELS 01 37 is not in the catalog,
  // the long TPL header behind ELL and AFL carries ELS 40 03.
  size_t len = hexToBytes(
      "3B4493153869000001378C202C900F002C252D0000001D3ECAE8A88184697290250917931540030C001007102F2F0C943A1432"
      "21032F2F2F2F2F2F2F",
      buf, sizeof(buf));
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_TRUE(h.has_afl);
  TEST_ASSERT_TRUE(h.has_tpl_addr);
  TEST_ASSERT_TRUE(h.ident_inner);
  TEST_ASSERT_EQUAL_HEX16(encodeManufacturer("ELS"), h.ident_m);
  TEST_ASSERT_EQUAL_HEX8(0x40, h.ident_version);
  TEST_ASSERT_EQUAL_HEX8(0x03, h.ident_type);
  TEST_ASSERT_EQUAL_HEX8(0x37, h.device_type);  // address fields stay the link layer ones
  Identification id = identify(h.ident_m, h.ident_version, h.ident_type);
  TEST_ASSERT_TRUE(id.family >= 0);
  TEST_ASSERT_EQUAL_STRING("elster", familyAt(id.family).id);
  // Without the long TPL header the identity is the link layer triple.
  Header q;
  TEST_ASSERT_TRUE(parseHeader(buf, 10, q));
  TEST_ASSERT_FALSE(q.ident_inner);
  TEST_ASSERT_EQUAL_HEX8(0x37, q.ident_type);
  // Relay PadPuls M2 (REL 50 37 outside, REL 50 03 inside), unencrypted.
  len = hexToBytes("2644AC482817000050377201281700AC485003870000002F2F0C01000000002F2F2F2F2F2F2F2F", buf, sizeof(buf));
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_TRUE(h.ident_inner);
  id = identify(h.ident_m, h.ident_version, h.ident_type);
  TEST_ASSERT_TRUE(id.family >= 0);
  TEST_ASSERT_EQUAL_STRING("padpulsm2", familyAt(id.family).id);
  Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL(Quantity::Energy, rd.value.quantity);
  // ABB B23: energy 0E 84 00 (VIFE 0x00 "no error") is the main value,
  // wmbusmeters prints 5249.17 kWh.
  len = hexToBytes(
      "844442040011223320027A3E0000200E840017495200000004FFA0150000000004FFA1150000000004FFA2150000000004FFA3150000"
      "000007FFA600000000000000000007FFA700000000000000000007FFA800000000000000000007FFA90000000000000000000DFD8E0007"
      "302E38322E31420DFFAA000B3030312D313131203332421F",
      buf, sizeof(buf));
  TEST_ASSERT_TRUE(len > 0);
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_FALSE(h.ident_inner);
  rd = decodeReading(buf, len, h);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL(Quantity::Energy, rd.value.quantity);
  TEST_ASSERT_EQUAL_INT32(524917, static_cast<int32_t>(rd.value.mantissa));
  // M field with bit 15 set (Sanxing sends KPL as 0xAE0C): bit ignored like
  // in wmbusmeters, the raw field stays in the header.
  char code[4];
  TEST_ASSERT_TRUE(decodeManufacturer(0xAE0C, code));
  TEST_ASSERT_EQUAL_STRING("KPL", code);
  id = identify(0xAE0C, 0x01, 0x02);
  TEST_ASSERT_TRUE(id.family >= 0);
  TEST_ASSERT_EQUAL_STRING("sanxing", familyAt(id.family).id);
}

static Quantity wantedQuantity(uint8_t q) {
  return q == 1 ? Quantity::Volume : q == 2 ? Quantity::Energy : Quantity::Hca;
}
struct SameQ {
  Quantity q;
  bool found;
  double value;
};
static bool findSameQ(const Value& v, void* ctx) {
  SameQ& s = *static_cast<SameQ*>(ctx);
  if (v.quantity != s.q || v.storage != 0 || v.tariff != 0 || v.subunit != 0 || v.synthetic ||
      v.function != RecordFunction::Instantaneous || v.kind != ValueKind::Number)
    return true;
  s.value = toDouble(v.mantissa, v.exp10);
  if (!strcmp(v.unit, "MJ")) s.value /= 3.6;
  s.found = true;
  return false;
}

void test_reference_vectors() {
  static uint8_t buf[300];
  const size_t n_vec = sizeof(kRefVectors) / sizeof(kRefVectors[0]);
  for (size_t i = 0; i < n_vec; ++i) {
    const RefVector& rv = kRefVectors[i];
    const int fam = familyIndex(rv.family);
    TEST_ASSERT_TRUE_MESSAGE(fam >= 0 && fam < 200, rv.family);
    FamStat& st = g_stat[fam];
    st.vectors++;
    const size_t len = hexToBytes(rv.hex, buf, sizeof(buf));
    // Wired M-Bus telegrams (68 L L 68) of the shared driver tests: wMBusScope
    // only receives wireless telegrams, not comparable.
    if (len > 4 && buf[0] == 0x68 && buf[3] == 0x68) {
      st.wired++;
      continue;
    }
    Header h;
    if (!parseHeader(buf, len, h)) continue;
    uint8_t key[16];
    const bool has_key = rv.key[0] != 0;
    if (has_key) hexToBytes(rv.key, key, 16);
    // wmbusmeters test telegrams without key are often pre-decrypted
    // simulations: the header says encrypted, the payload is plain text. Only
    // accepted where the plain text proves itself (ELL payload CRC, 2F 2F).
    bool simulated = false;
    if (!has_key && h.has_ell && h.ell_encrypted && h.ell_crc_offset + 2 <= len &&
        crc16(buf + h.ell_crc_offset + 2, len - h.ell_crc_offset - 2) ==
            static_cast<uint16_t>(buf[h.ell_crc_offset] | (buf[h.ell_crc_offset + 1] << 8))) {
      h.ell_encrypted = false;
      parseAfterEll(buf, len, h, h.ell_crc_offset + 2);
      simulated = true;
    }
    if (!has_key && (h.tpl == TplType::Short || h.tpl == TplType::Long) &&
        (h.security_mode == 5 || h.security_mode == 7) && h.encrypted_blocks > 0) {
      const size_t apl = aplOffset(h);
      if (apl + 2 <= len && buf[apl] == 0x2F && buf[apl + 1] == 0x2F) {
        h.decrypted = true;
        simulated = true;
      }
    }
    if (simulated) st.simulated++;
    Security sec = decryptTelegram(buf, len, h, has_key ? key : nullptr);
    // Diehl PRIOS: the reference telegrams stand for own meters (D61).
    if (h.diehl_prios && descramblePrios(buf, len, h)) sec = Security::Descrambled;
    // Identity triple (link layer, or the long TPL header behind a radio
    // converter); known only after an encrypted ELL has been removed.
    const Identification id = identify(h.ident_m, h.ident_version, h.ident_type);
    const bool own = id.family == fam;
    if (own) st.ident++;
    else if (tripleInFamily(fam, h.ident_m, h.ident_version, h.ident_type)) {
      g_ident_fail++;  // own triple resolved to another family
      printf("IDENT_FAIL %s %s\n", rv.family, id.family >= 0 ? familyAt(id.family).id : "-");
    } else {
      st.ident_foreign++;  // vector of another device type (shared driver tests)
    }
    if (h.ident_inner) st.inner++;
    if (has_key && sec == Security::Decrypted) st.decrypt_ok++;
    if (has_key && sec == Security::DecryptFailed) st.decrypt_fail++;
    const Reading rd = decodeReading(buf, len, h);
    if (rd.result == DecodeResult::Ok) st.decoded++;
    uint32_t nv = 0;
    forEachValue(buf, len, h, countValue, &nv);
    st.values += nv;
    g_total_values += nv;
    if (rv.q == 0) continue;
    // Only telegrams of this family's own device types are compared; the
    // driver tests also contain telegrams of other types (counted apart).
    if (!own) continue;
    if (!has_key && (sec == Security::Encrypted || sec == Security::Unsupported)) {
      st.skipped_enc++;
      continue;
    }
    // Compact frames (CI 0x79/0x7B: format signature instead of DIF/VIF)
    // are not evaluated yet: counted apart, not compared.
    if (h.has_tpl_ci && (h.tpl_ci == 0x79 || h.tpl_ci == 0x7B)) {
      st.compact++;
      continue;
    }
    st.compared++;
    const double expect = atof(rv.expect);
    bool ok = false;
    double got = 0;
    if (rd.has_value) {
      got = toDouble(rd.value.mantissa, rd.value.exp10);
      const Quantity q = rd.value.quantity;
      if (rv.q == 1 && q == Quantity::Volume) ok = true;
      else if (rv.q == 2 && q == Quantity::Energy) {
        if (!strcmp(rd.value.unit, "MJ")) got /= 3.6;
        ok = true;
      } else if (rv.q == 3 && q == Quantity::Hca) ok = true;
      const double diff = got - expect;
      const double tol = 1e-6 + 1e-6 * (expect < 0 ? -expect : expect);
      ok = ok && diff <= tol && diff >= -tol;
    }
    // wmbusmeters names a heat meter's volume or energy as its first value
    // where wMBusScope shows the other one: compare the value of the same
    // quantity (current period, no tariff) instead.
    if (!ok && rd.has_value && rd.value.quantity != wantedQuantity(rv.q)) {
      SameQ sq{wantedQuantity(rv.q), false, 0};
      forEachValue(buf, len, h, findSameQ, &sq);
      if (sq.found) {
        got = sq.value;
        const double diff = got - expect;
        const double tol = 1e-6 + 1e-6 * (expect < 0 ? -expect : expect);
        ok = diff <= tol && diff >= -tol;
        if (ok) st.other_quantity++;
      }
    }
    if (ok) st.passed++;
    else {
      const Driver d = rd.driver;
      printf("VALUE_DIFF %s expect=%s got=%s%.6f result=%s sec=%s driver=%s\n", rv.family, rv.expect,
             rd.has_value ? "" : "none/", got, toString(rd.result), toString(sec), toString(rd.driver));
      if (d != Driver::Oms && d != Driver::None) g_own_driver_fail++;
    }
  }
  for (size_t f = 0; f < familyCount() && f < 200; ++f) {
    const FamStat& s = g_stat[f];
    if (!s.vectors) continue;
    printf("REF %s vectors=%u ident=%u other_type=%u decrypted=%u decrypt_failed=%u decoded=%u compared=%u passed=%u values=%u skipped_encrypted=%u wired=%u simulated=%u other_quantity=%u compact=%u inner=%u\n",
           familyAt(f).id, s.vectors, s.ident, s.ident_foreign, s.decrypt_ok, s.decrypt_fail, s.decoded, s.compared,
           s.passed, s.values, s.skipped_enc, s.wired, s.simulated, s.other_quantity, s.compact, s.inner);
  }
  printf("REF_TOTAL vectors=%u values=%u ident_fail=%u own_driver_fail=%u\n", static_cast<unsigned>(n_vec),
         static_cast<unsigned>(g_total_values), static_cast<unsigned>(g_ident_fail),
         static_cast<unsigned>(g_own_driver_fail));
  TEST_ASSERT_EQUAL_UINT32(0, g_ident_fail);
  TEST_ASSERT_EQUAL_UINT32(0, g_own_driver_fail);
}

// Manufacturer status flags (wmbus_flags) against the text wmbusmeters prints
// for the same public test telegrams. Compared as word sets; TPL status words
// (wmbusmeters merges them into "status") and words for undocumented bits are
// ignored on both sides.
static bool ignoredFlagWord(const char* w, size_t n) {
  static const char* const tpl[] = {"OK", "POWER_LOW", "PERMANENT_ERROR", "TEMPORARY_ERROR", "BUSY", "ERROR", "ABNORMAL"};
  for (const char* t : tpl)
    if (strlen(t) == n && !strncmp(w, t, n)) return true;
  if (n > 8 && !strncmp(w, "TPL_STS_", 8)) return true;
  if (n > 8 && !strncmp(w, "UNKNOWN_", 8)) return true;
  // wmbusmeters writes undocumented bits as <FIELD>_<hex>
  size_t i = n;
  while (i > 0 && isxdigit(static_cast<unsigned char>(w[i - 1]))) --i;
  return i > 1 && i < n && w[i - 1] == '_' && isdigit(static_cast<unsigned char>(w[n - 1]));
}
// Every word of `a` (not ignored) also appears in `b`.
static bool flagWordsIn(const char* a, const char* b) {
  for (const char* p = a; *p;) {
    while (*p == ' ') ++p;
    const char* q = p;
    while (*q && *q != ' ') ++q;
    const size_t n = q - p;
    if (n && !ignoredFlagWord(p, n)) {
      bool found = false;
      for (const char* r = b; *r && !found;) {
        while (*r == ' ') ++r;
        const char* e = r;
        while (*e && *e != ' ') ++e;
        found = static_cast<size_t>(e - r) == n && !strncmp(p, r, n);
        r = e;
      }
      if (!found) return false;
    }
    p = q;
  }
  return true;
}
struct FlagFind { const char* field; char text[96]; bool found; };
static bool flagCb(const Value& v, void* ctx) {
  FlagFind& f = *static_cast<FlagFind*>(ctx);
  if (v.kind == ValueKind::Flags && !strcmp(v.key, f.field)) {
    strlcpy(f.text, v.text, sizeof(f.text));
    f.found = true;
    return false;
  }
  return true;
}

void test_flag_vectors() {
  static uint8_t buf[300];
  const size_t n_vec = sizeof(kFlagVectors) / sizeof(kFlagVectors[0]);
  unsigned compared = 0, matched = 0, missing = 0, differ = 0, skipped = 0, nothing = 0;
  for (size_t i = 0; i < n_vec; ++i) {
    const FlagVector& fv = kFlagVectors[i];
    const size_t len = hexToBytes(fv.hex, buf, sizeof(buf));
    Header h;
    if (len > 4 && buf[0] == 0x68 && buf[3] == 0x68) {
      ++skipped;  // wired M-Bus frame
      continue;
    }
    if (!parseHeader(buf, len, h)) {
      ++skipped;
      continue;
    }
    const Security sec = decryptTelegram(buf, len, h, nullptr);
    if (sec == Security::Encrypted || sec == Security::Unsupported) {
      ++skipped;  // pre-decrypted simulation, not comparable
      continue;
    }
    FlagFind f{fv.field, "", false};
    forEachValue(buf, len, h, flagCb, &f);
    ++compared;
    if (!f.found && flagWordsIn(fv.expect, "")) {
      ++nothing;  // only TPL words expected, no flag record in the telegram
      continue;
    }
    if (!f.found) {
      ++missing;
      printf("FLAG_MISSING %s %s\n", fv.driver, fv.field);
      continue;
    }
    if (flagWordsIn(fv.expect, f.text) && flagWordsIn(f.text, fv.expect)) {
      ++matched;
    } else {
      ++differ;
      printf("FLAG_DIFF %s %s expect=\"%s\" got=\"%s\"\n", fv.driver, fv.field, fv.expect, f.text);
    }
  }
  printf("FLAG_TOTAL vectors=%u compared=%u matched=%u differ=%u missing=%u tpl_only=%u skipped=%u\n",
         static_cast<unsigned>(n_vec), compared, matched, differ, missing, nothing, skipped);
  TEST_ASSERT_EQUAL_UINT32(0, differ);
}

// Named values of the Ei6500 reference telegram (wmbusmeters test "Smokey3").
struct Seen {
  int alarm_counter = -1, test_button_counter = -1, dust = -1;
  bool install_ok = false, battery_ok = false, status_ok = false;
};
static bool seenCb(const Value& v, void* ctx) {
  Seen& s = *static_cast<Seen*>(ctx);
  if (!strcmp(v.key, "alarm_counter")) s.alarm_counter = static_cast<int>(v.mantissa);
  if (!strcmp(v.key, "test_button_counter")) s.test_button_counter = static_cast<int>(v.mantissa);
  if (!strcmp(v.key, "dust_level")) s.dust = static_cast<int>(v.mantissa);
  if (!strcmp(v.key, "installation_date"))
    s.install_ok = v.valid && v.year == 2022 && v.month == 5 && v.day == 24;
  if (!strcmp(v.key, "battery_voltage")) s.battery_ok = v.mantissa == 300 && v.exp10 == -2;
  if (!strcmp(v.key, "status")) s.status_ok = !strcmp(v.text, "OK");
  return true;
}

void test_ei6500_named_values() {
  static uint8_t buf[120];
  const char* hex =
      "58442515747209010C1A7A900000000BFD0F070101046D3406D82502FD17000082206CD825426CD0238440FF2C020F11008250FD610100"
      "82506CD8258260FD6100008360FD3100000082606C01018270FD61020082706CD825";
  const size_t len = hexToBytes(hex, buf, sizeof(buf));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  Seen s;
  const ValueResult r = forEachValue(buf, len, h, seenCb, &s);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, r.result);
  TEST_ASSERT_EQUAL(Driver::EiSmoke, r.driver);
  TEST_ASSERT_EQUAL(1, s.alarm_counter);
  TEST_ASSERT_EQUAL(2, s.test_button_counter);
  TEST_ASSERT_EQUAL(2, s.dust);
  TEST_ASSERT_TRUE(s.install_ok);
  TEST_ASSERT_TRUE(s.battery_ok);
  TEST_ASSERT_TRUE(s.status_ok);
}

// Techem MK Radio 3 (wmbusmeters test vector, CI A2): total 13.8, due 8.9
// at 2018-12-31, current date 2019-04-27.
void test_techem_mkradio3() {
  static uint8_t buf[64];
  const size_t len = hexToBytes("2F446850313233347462A2069F255900B029310000000306060906030609070606050509050505050407040605070500",
                                buf, sizeof(buf));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_EQUAL(TplType::Mfct, h.tpl);
  TEST_ASSERT_EQUAL(Security::Unknown, securityOf(buf, len, h));
  const Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, rd.result);
  TEST_ASSERT_EQUAL(Driver::TechemMkRadio3, rd.driver);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL_INT32(138, static_cast<int32_t>(rd.value.mantissa));
  TEST_ASSERT_EQUAL(-1, rd.value.exp10);
  const ExtraValue& due = rd.extras.v[static_cast<size_t>(Extra::DueValue)];
  TEST_ASSERT_TRUE(due.present);
  TEST_ASSERT_EQUAL_INT32(89, due.mantissa);
  const ExtraValue& dd = rd.extras.v[static_cast<size_t>(Extra::DueDate)];
  TEST_ASSERT_TRUE(dd.date_valid);
  TEST_ASSERT_EQUAL(2018, dd.year);
  TEST_ASSERT_EQUAL(12, dd.month);
  TEST_ASSERT_EQUAL(31, dd.day);
  TEST_ASSERT_TRUE(rd.has_datetime);
  TEST_ASSERT_EQUAL(2019, rd.datetime.year);
  TEST_ASSERT_EQUAL(4, rd.datetime.month);
  TEST_ASSERT_EQUAL(27, rd.datetime.day);
}

// Diehl IZAR PRIOS (wmbusmeters test telegrams IzarWater, IzarWater2):
// address as wmbusmeters shows it, values only after descramblePrios (own
// meters), nothing for a meter that is not descrambled (D61).
void test_diehl_izar() {
  static uint8_t buf[64];
  size_t len = hexToBytes("1944304C72242421D401A2013D4013DD8B46A4999C1293E582CC", buf, sizeof(buf));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_TRUE(h.diehl_prios);
  TEST_ASSERT_EQUAL_STRING("21242472", h.id);  // SAP: ID as on air, water meter
  TEST_ASSERT_EQUAL(0x07, h.device_type);
  // Not descrambled (another person's meter): no values.
  TEST_ASSERT_EQUAL(Security::Scrambled, securityOf(buf, len, h));
  Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_EQUAL(DecodeResult::Scrambled, rd.result);
  TEST_ASSERT_FALSE(rd.has_value);
  // Own meter.
  TEST_ASSERT_TRUE(descramblePrios(buf, len, h));
  TEST_ASSERT_EQUAL(Security::Descrambled, securityOf(buf, len, h));
  rd = decodeReading(buf, len, h);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, rd.result);
  TEST_ASSERT_EQUAL(Driver::DiehlIzar, rd.driver);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL_INT32(3488, static_cast<int32_t>(rd.value.mantissa));  // 3.488 m³
  TEST_ASSERT_EQUAL(-3, rd.value.exp10);
  const ExtraValue& due = rd.extras.v[static_cast<size_t>(Extra::DueValue)];
  TEST_ASSERT_TRUE(due.present);
  TEST_ASSERT_EQUAL_INT32(3486, due.mantissa);
  const ExtraValue& dd = rd.extras.v[static_cast<size_t>(Extra::DueDate)];
  TEST_ASSERT_TRUE(dd.date_valid);
  TEST_ASSERT_EQUAL(2019, dd.year);
  TEST_ASSERT_EQUAL(9, dd.month);
  TEST_ASSERT_EQUAL(30, dd.day);
  struct Seen { bool battery, period, alarms; } s{};
  forEachValue(buf, len, h,
               [](const Value& v, void* cp) {
                 Seen& x = *static_cast<Seen*>(cp);
                 if (!strcmp(v.key, "remaining_battery_life")) {
                   x.battery = v.mantissa == 145 && v.exp10 == -1;
                 } else if (!strcmp(v.key, "transmit_period")) {
                   x.period = v.mantissa == 8;
                 } else if (!strcmp(v.key, "alarms")) {
                   x.alarms = !strcmp(v.text, "METER_BLOCKED UNDERFLOW");
                   if (!x.alarms) printf("IZAR alarms: %s\n", v.text);
                 }
                 return true;
               },
               &s);
  TEST_ASSERT_TRUE(s.battery);
  TEST_ASSERT_TRUE(s.period);
  TEST_ASSERT_TRUE(s.alarms);
  // DME: address field swapped (ID from bytes 6..9).
  len = hexToBytes("2944A511780729662366A20118001378D3B3DB8CEDD77731F25832AAF3DA8CADF9774EA673172E8C61F2", buf, sizeof(buf));
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_EQUAL_STRING("66236629", h.id);
  TEST_ASSERT_EQUAL(0x78, h.version);
  TEST_ASSERT_EQUAL(0x07, h.device_type);
  TEST_ASSERT_TRUE(descramblePrios(buf, len, h));
  rd = decodeReading(buf, len, h);
  TEST_ASSERT_TRUE(rd.has_value);
  TEST_ASSERT_EQUAL_INT32(16760, static_cast<int32_t>(rd.value.mantissa));
}

// Unknown manufacturer specific layout: unsupported, NOT "encrypted".
void test_unknown_mfct_is_not_encrypted() {
  static uint8_t buf[40];
  const size_t len = hexToBytes("1E44685031323334FF72A2000102030405060708090A0B0C0D0E0F1011121314", buf, sizeof(buf));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  const Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_EQUAL(DecodeResult::UnsupportedFormat, rd.result);
  TEST_ASSERT_EQUAL(Security::Unknown, securityOf(buf, len, h));
}

// Mode 5 with a wrong key: decryption_failed, values not decoded.
void test_mode5_wrong_key() {
  const size_t n_vec = sizeof(kRefVectors) / sizeof(kRefVectors[0]);
  static uint8_t buf[300];
  for (size_t i = 0; i < n_vec; ++i) {
    const RefVector& rv = kRefVectors[i];
    if (strcmp(rv.family, "fhkvdataiv") != 0 || !rv.key[0]) continue;
    const size_t len = hexToBytes(rv.hex, buf, sizeof(buf));
    Header h;
    TEST_ASSERT_TRUE(parseHeader(buf, len, h));
    uint8_t key[16];
    hexToBytes(rv.key, key, 16);
    key[0] ^= 0x01;
    TEST_ASSERT_EQUAL(Security::DecryptFailed, decryptTelegram(buf, len, h, key));
    TEST_ASSERT_NOT_EQUAL(DecodeResult::Ok, decodeReading(buf, len, h).result);
    return;
  }
  TEST_FAIL_MESSAGE("no keyed fhkvdataiv vector");
}

// AES-CMAC, RFC 4493 section 4 test vectors.
void test_aes_cmac_rfc4493() {
  uint8_t key[16], msg[64], mac[16], exp[16];
  hexToBytes("2b7e151628aed2a6abf7158809cf4f3c", key, 16);
  hexToBytes("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
             "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710",
             msg, 64);
  const struct {
    size_t n;
    const char* mac;
  } v[] = {{0, "bb1d6929e95937287fa37d129b756746"},
           {16, "070a16b46b4d4144f79bdd9dd04a287c"},
           {40, "dfa66747de9ae63030ca32611497c827"},
           {64, "51f0bebf7e3b9d92fc49741779363cfe"}};
  for (const auto& t : v) {
    CmacPart part{msg, t.n};
    aesCmac(key, &part, 1, mac);
    hexToBytes(t.mac, exp, 16);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, mac, 16);
  }
  // Same message split into parts across block borders.
  const CmacPart parts[3] = {{msg, 7}, {msg + 7, 20}, {msg + 27, 13}};
  aesCmac(key, parts, 3, mac);
  hexToBytes("dfa66747de9ae63030ca32611497c827", exp, 16);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, mac, 16);
}

static bool printValueCb(const Value& v, void*) {
  if (v.kind == ValueKind::Number)
    printf("  mode7 value %s = %lld e%d %s\n", v.key, static_cast<long long>(v.mantissa), v.exp10, v.unit);
  else
    printf("  mode7 value %s = %s\n", v.key, v.text);
  return true;
}

// Security mode 7 (OMS security profile B): example from the XEE
// documentation with its published key (wmbusmeters driver test xeeny):
// ELL I, AFL with message counter and 8 byte CMAC, short TPL, CFG 0x0720
// (mode 7, 2 blocks), CFG extension 0x10 (KDF 1).
void test_mode7_xee() {
  static const char* kHex =
      "4344A5601900000002378C2080900F002C25265B0000F1D5D79FDD106B1B7A8020200710671E3B8F9E1767A5D00A8105A70B6E7134"
      "88867AE3963AA200536119DEBF3C7B";
  uint8_t buf[80], orig[80], key[16];
  const size_t len = hexToBytes(kHex, buf, sizeof(buf));
  memcpy(orig, buf, len);
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_TRUE(h.has_ell);
  TEST_ASSERT_TRUE(h.has_afl);
  TEST_ASSERT_EQUAL(7, h.security_mode);
  TEST_ASSERT_EQUAL(2, h.encrypted_blocks);
  TEST_ASSERT_TRUE(h.has_cfg_ext);
  TEST_ASSERT_EQUAL_HEX8(0x10, h.cfg_ext);
  TEST_ASSERT_EQUAL_HEX8(0x25, h.afl_mcl);
  TEST_ASSERT_EQUAL(18, h.afl_counter_offset);
  TEST_ASSERT_EQUAL(22, h.afl_mac_offset);
  TEST_ASSERT_EQUAL(8, h.afl_mac_len);
  TEST_ASSERT_EQUAL(36, aplOffset(h));
  TEST_ASSERT_EQUAL(Security::Encrypted, securityOf(buf, len, h));
  TEST_ASSERT_EQUAL(DecodeResult::Encrypted, decodeReading(buf, len, h).result);
  // Wrong key: the MAC fails, the data stays untouched.
  hexToBytes("33112233445566778899AABBCCDDEEEE", key, 16);
  key[15] ^= 0x01;
  TEST_ASSERT_EQUAL(Security::DecryptFailed, decryptTelegram(buf, len, h, key));
  TEST_ASSERT_FALSE(h.decrypted);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(orig, buf, len);
  // Right key: MAC ok, 2F 2F at the start of the application data.
  key[15] ^= 0x01;
  TEST_ASSERT_EQUAL(Security::Decrypted, decryptTelegram(buf, len, h, key));
  TEST_ASSERT_TRUE(h.decrypted);
  TEST_ASSERT_EQUAL_HEX8(0x2F, buf[36]);
  TEST_ASSERT_EQUAL_HEX8(0x2F, buf[37]);
  uint32_t nv = 0;
  const ValueResult r = forEachValue(buf, len, h, printValueCb, nullptr);
  forEachValue(buf, len, h, countValue, &nv);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, r.result);
  TEST_ASSERT_TRUE(nv >= 2);
}

// Techem FHKV data IV with mode 7 (wmbusmeters test "Room", pre-decrypted
// simulation): ELL I, AFL, short TPL with CFG extension. The application data
// starts behind the extension byte.
void test_mode7_techem_layout() {
  static const char* kHex =
      "3E446850655527266A088C2000900F002C25DC4A0500FDD3B109719CA3717A3C001007102F2F036E6B0200436EE70100426C3F3C0F0F"
      "15380EC8D8592B0E14";
  uint8_t buf[80];
  const size_t len = hexToBytes(kHex, buf, sizeof(buf));
  Header h;
  TEST_ASSERT_TRUE(parseHeader(buf, len, h));
  TEST_ASSERT_EQUAL_HEX8(0x8C, h.ell_ci);
  TEST_ASSERT_TRUE(h.has_afl);
  TEST_ASSERT_EQUAL(7, h.security_mode);
  TEST_ASSERT_EQUAL(1, h.encrypted_blocks);
  TEST_ASSERT_TRUE(h.afl_counter_offset > 0);
  TEST_ASSERT_EQUAL(Security::Encrypted, securityOf(buf, len, h));
  const size_t apl = aplOffset(h);
  TEST_ASSERT_EQUAL(36, apl);
  TEST_ASSERT_EQUAL_HEX8(0x2F, buf[apl]);
  TEST_ASSERT_EQUAL_HEX8(0x2F, buf[apl + 1]);
  // As plain text (simulation) the records are read from there.
  h.decrypted = true;
  const Reading rd = decodeReading(buf, len, h);
  TEST_ASSERT_EQUAL(DecodeResult::Ok, rd.result);
}

#ifdef ARDUINO
#include <Arduino.h>
void setup() {
  delay(2000);
  UNITY_BEGIN();
  RUN_TEST(test_aes_fips197);
  RUN_TEST(test_catalog_basics);
  RUN_TEST(test_catalog_all_triples);
  RUN_TEST(test_ei6500_named_values);
  RUN_TEST(test_techem_mkradio3);
  RUN_TEST(test_diehl_izar);
  RUN_TEST(test_unknown_mfct_is_not_encrypted);
  RUN_TEST(test_mode5_wrong_key);
  RUN_TEST(test_ell_aes_ctr);
  RUN_TEST(test_aes_cmac_rfc4493);
  RUN_TEST(test_mode7_xee);
  RUN_TEST(test_mode7_techem_layout);
  RUN_TEST(test_inner_identity_and_neutral_vife);
  RUN_TEST(test_reference_vectors);
  RUN_TEST(test_flag_vectors);
  UNITY_END();
}
void loop() {}
#else
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_aes_fips197);
  RUN_TEST(test_catalog_basics);
  RUN_TEST(test_catalog_all_triples);
  RUN_TEST(test_ei6500_named_values);
  RUN_TEST(test_techem_mkradio3);
  RUN_TEST(test_diehl_izar);
  RUN_TEST(test_unknown_mfct_is_not_encrypted);
  RUN_TEST(test_mode5_wrong_key);
  RUN_TEST(test_ell_aes_ctr);
  RUN_TEST(test_aes_cmac_rfc4493);
  RUN_TEST(test_mode7_xee);
  RUN_TEST(test_mode7_techem_layout);
  RUN_TEST(test_inner_identity_and_neutral_vife);
  RUN_TEST(test_reference_vectors);
  RUN_TEST(test_flag_vectors);
  return UNITY_END();
}
#endif
