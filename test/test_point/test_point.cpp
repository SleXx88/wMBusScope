// Unit tests for the exact decimal arithmetic of measuring points
// (src/scanner/point_math.h, D67). Values worked out by hand; scenario of
// the specification: old meter end 128.450 m3, new meter from 0.000 m3, now
// 2.350 m3 -> point 130.800 m3.
#include <unity.h>

#include "../flash_wear_stub.h"

#include "../../src/scanner/point_math.h"

using namespace scanner;

// Unity is built without 64-bit support here: compare as text.
static void eq64(long long expected, long long actual, int line) {
  char e[24], a[24];
  snprintf(e, sizeof(e), "%lld", expected);
  snprintf(a, sizeof(a), "%lld", actual);
  UNITY_TEST_ASSERT_EQUAL_STRING(e, a, line, nullptr);
}
#define EQ64(e, a) eq64((e), (a), __LINE__)

void setUp() {}
void tearDown() {}

static void test_parse() {
  int64_t u = 0;
  TEST_ASSERT_TRUE(parseMicro("128,450", u));
  EQ64(128450000, u);
  TEST_ASSERT_TRUE(parseMicro("128.45", u));
  EQ64(128450000, u);
  TEST_ASSERT_TRUE(parseMicro("0", u));
  EQ64(0, u);
  TEST_ASSERT_TRUE(parseMicro("-0.5", u));
  EQ64(-500000, u);
  TEST_ASSERT_TRUE(parseMicro(" 77 ", u));
  EQ64(77000000, u);
  TEST_ASSERT_TRUE(parseMicro(".5", u));
  EQ64(500000, u);
  TEST_ASSERT_FALSE(parseMicro("1.2345678", u));    // 7 decimals
  TEST_ASSERT_FALSE(parseMicro("1234567890123", u));  // 13 digits
  TEST_ASSERT_FALSE(parseMicro("", u));
  TEST_ASSERT_FALSE(parseMicro(".", u));
  TEST_ASSERT_FALSE(parseMicro("1e3", u));
  TEST_ASSERT_FALSE(parseMicro("1.000,5", u));
  TEST_ASSERT_FALSE(parseMicro(nullptr, u));
}

static void test_format() {
  char b[32];
  formatMicro(130800000, b, sizeof(b), 3);
  TEST_ASSERT_EQUAL_STRING("130.800", b);
  formatMicro(130800000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("130.8", b);
  formatMicro(-500000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("-0.5", b);
  formatMicro(0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("0", b);
  formatMicro(1, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("0.000001", b);
  TEST_ASSERT_EQUAL_INT(2, microDecimals(128450000));
  TEST_ASSERT_EQUAL_INT(0, microDecimals(77000000));
  TEST_ASSERT_EQUAL_INT(6, microDecimals(-1));
}

static void test_add() {
  // the example: new meter 2.350 m3 (mantissa 2350, 10^-3) + offset 128.450
  int64_t m = 2350;
  int8_t e = -3;
  const int64_t offset = 128450000 - 0;  // old end - new start
  addMicro(m, e, offset);
  EQ64(130800, m);
  TEST_ASSERT_EQUAL_INT(-3, e);
  // integer kWh + 0.5 -> one decimal
  m = 5;
  e = 0;
  addMicro(m, e, 500000);
  EQ64(55, m);
  TEST_ASSERT_EQUAL_INT(-1, e);
  // finer meter precision than 1e-6 stays
  m = 12345;
  e = -7;
  addMicro(m, e, 1000000);
  EQ64(10012345, m);
  TEST_ASSERT_EQUAL_INT(-7, e);
  // negative offset (new meter starts above the old end)
  m = 5000;
  e = -3;
  addMicro(m, e, -2000000);
  EQ64(3000, m);
  // zero offset: unchanged
  m = 77;
  e = -3;
  addMicro(m, e, 0);
  EQ64(77, m);
  TEST_ASSERT_EQUAL_INT(-3, e);
  EQ64(2350000, toMicro(2350, -3));
  EQ64(500000000, toMicro(5, 2));
}

static void test_two_changes() {
  // 1st meter ends at 128.450, 2nd runs 0 -> 40.000, 3rd starts at 1.000
  int64_t off = 0;
  off += 128450000 - 0;
  off += 40000000 - 1000000;
  EQ64(167450000, off);
  int64_t m = 1500;  // 3rd meter shows 1.500
  int8_t e = -3;
  addMicro(m, e, off);
  EQ64(168950, m);  // 128.450 + 40.000 + 0.500
}

#include <Arduino.h>
void setup() {
  delay(2000);
  UNITY_BEGIN();
  RUN_TEST(test_parse);
  RUN_TEST(test_format);
  RUN_TEST(test_add);
  RUN_TEST(test_two_changes);
  UNITY_END();
}

void loop() {}
