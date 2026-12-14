// Unit tests for the stored form of the whitelist (src/scanner/meter_list.h,
// D72): the first block keeps the layout of 1.1.0, meters 9 to 16 are in a
// second one. All ids are synthetic.
#include <unity.h>

#include "../flash_wear_stub.h"

#include "../../src/scanner/meter_list.h"

using namespace scanner;

static MeterConfig g_list[16];

static const MeterConfig& at(size_t i) { return g_list[i]; }

void setUp() {
  for (size_t i = 0; i < 16; ++i) {
    g_list[i] = MeterConfig{};
    snprintf(g_list[i].id, sizeof(g_list[i].id), "990000%02u", static_cast<unsigned>(i + 1));
    strcpy(g_list[i].manufacturer, "QDS");
    snprintf(g_list[i].name, sizeof(g_list[i].name), "Test %u", static_cast<unsigned>(i + 1));
  }
}
void tearDown() {}

// Loads both blocks like metersBegin().
static size_t load(const MeterBlock& a, const MeterBlock* b, MeterConfig* out, size_t cap) {
  size_t n = appendMeterBlock(a, out, 0, cap);
  if (b) n = appendMeterBlock(*b, out, n, cap);
  return n;
}

static void test_layout_of_1_1_0() {
  // version, count, then 38 bytes per entry: id[9], manufacturer[4], name[25]
  const MeterBlock b = packMeterBlock(0, 2, at);
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&b);
  TEST_ASSERT_EQUAL_UINT32(306, sizeof(b));
  TEST_ASSERT_EQUAL_UINT8(1, p[0]);
  TEST_ASSERT_EQUAL_UINT8(2, p[1]);
  TEST_ASSERT_EQUAL_STRING("99000001", reinterpret_cast<const char*>(p + 2));
  TEST_ASSERT_EQUAL_STRING("QDS", reinterpret_cast<const char*>(p + 2 + 9));
  TEST_ASSERT_EQUAL_STRING("Test 1", reinterpret_cast<const char*>(p + 2 + 13));
  TEST_ASSERT_EQUAL_STRING("99000002", reinterpret_cast<const char*>(p + 2 + 38));
}

static void test_old_block_only() {
  MeterConfig out[16];
  const MeterBlock a = packMeterBlock(0, 8, at);
  TEST_ASSERT_TRUE(validMeterBlock(a, sizeof(a)));
  TEST_ASSERT_EQUAL_UINT32(8, load(a, nullptr, out, 16));
  TEST_ASSERT_EQUAL_MEMORY(g_list, out, 8 * sizeof(MeterConfig));
}

static void test_round_trip() {
  for (size_t n = 0; n <= 16; ++n) {
    MeterConfig out[16];
    const MeterBlock a = packMeterBlock(0, n, at), b = packMeterBlock(1, n, at);
    TEST_ASSERT_EQUAL_UINT8(n < 8 ? n : 8, a.count);
    TEST_ASSERT_EQUAL_UINT8(n < 8 ? 0 : n - 8, b.count);
    TEST_ASSERT_EQUAL_UINT32(n, load(a, &b, out, 16));
    if (n) TEST_ASSERT_EQUAL_MEMORY(g_list, out, n * sizeof(MeterConfig));
  }
}

// Removing meter 3 of 10: block 1 is written, then the power fails. Block 2
// is still the old one and its first entry is in both.
static void test_interrupted_removal() {
  const MeterBlock old2 = packMeterBlock(1, 10, at);
  for (size_t i = 2; i + 1 < 10; ++i) g_list[i] = g_list[i + 1];
  const MeterBlock new1 = packMeterBlock(0, 9, at);
  MeterConfig out[16];
  TEST_ASSERT_EQUAL_UINT32(9, load(new1, &old2, out, 16));
  TEST_ASSERT_EQUAL_MEMORY(g_list, out, 9 * sizeof(MeterConfig));
}

static void test_small_board_ignores_second_block() {
  MeterConfig out[8];
  const MeterBlock a = packMeterBlock(0, 12, at), b = packMeterBlock(1, 12, at);
  TEST_ASSERT_EQUAL_UINT32(8, load(a, &b, out, 8));
  TEST_ASSERT_EQUAL_MEMORY(g_list, out, sizeof(out));
}

static void test_invalid_blocks() {
  MeterBlock a = packMeterBlock(0, 3, at);
  TEST_ASSERT_FALSE(validMeterBlock(a, 0));
  TEST_ASSERT_FALSE(validMeterBlock(a, sizeof(a) - 1));
  a.version = 2;
  TEST_ASSERT_FALSE(validMeterBlock(a, sizeof(a)));
  a.version = 1;
  a.count = 9;
  TEST_ASSERT_FALSE(validMeterBlock(a, sizeof(a)));
}

static void test_unterminated_text() {
  MeterBlock a = packMeterBlock(0, 1, at);
  memset(a.cfg[0].name, 'x', sizeof(a.cfg[0].name));
  MeterConfig out[16];
  TEST_ASSERT_EQUAL_UINT32(1, load(a, nullptr, out, 16));
  TEST_ASSERT_EQUAL_UINT32(sizeof(out[0].name) - 1, strlen(out[0].name));
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_layout_of_1_1_0);
  RUN_TEST(test_old_block_only);
  RUN_TEST(test_round_trip);
  RUN_TEST(test_interrupted_removal);
  RUN_TEST(test_small_board_ignores_second_block);
  RUN_TEST(test_invalid_blocks);
  RUN_TEST(test_unterminated_text);
  UNITY_END();
}

#include <Arduino.h>
void setup() {
  delay(2000);
  runAll();
}

void loop() {}
