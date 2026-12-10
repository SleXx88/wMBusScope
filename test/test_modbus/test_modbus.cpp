// Unit tests for the Modbus TCP register map and protocol handling
// (src/modbus/modbus_map.h, D68). Synthetic values only; expected float
// bit patterns computed with Python struct.pack('>f', x).
#include <unity.h>

#include "../flash_wear_stub.h"

#include "../../src/modbus/modbus_map.h"

using namespace modbus;

static PointValues g_slots[kMaxSlots];

void setUp() {
  for (auto& p : g_slots) p = PointValues{};
}
void tearDown() {}

static Image image(bool low_first = false) {
  Image im;
  im.slots = g_slots;
  im.low_first = low_first;
  im.now_ms = 5000000;
  im.stale_s = 3600;
  im.sys.used_slots = 1;
  im.sys.fw[0] = 1;
  return im;
}

// Request ADU: transaction 0x1234, unit 1, function, start, quantity.
static size_t req(uint8_t* b, uint8_t fc, uint16_t start, uint16_t qty) {
  const uint8_t r[] = {0x12, 0x34, 0, 0, 0, 6, 1, fc, uint8_t(start >> 8), uint8_t(start), uint8_t(qty >> 8), uint8_t(qty)};
  memcpy(b, r, sizeof(r));
  return sizeof(r);
}
static uint16_t reg(const uint8_t* resp, size_t i) { return uint16_t(resp[9 + 2 * i] << 8 | resp[10 + 2 * i]); }

static void fillPoint(PointValues& p) {
  p.used = true;
  strcpy(p.point, "99999901");
  p.status = kStUsed | kStValue | kStFresh;
  p.reading = 130.8f;
  p.today = 0.077f;
  p.t_flow = 12.5f;
  p.rssi = -71;
  p.seen = true;
  p.last_ms = 5000000 - 120000;  // 120 s ago
  p.unit = kUnitM3;
  p.meter_no = 99999901;
  p.reading_i = 130800;
  p.reading_scale = -3;
  p.reading_i_ok = true;
}

static void test_adu_length() {
  uint8_t b[12];
  req(b, 4, 0, 1);
  TEST_ASSERT_EQUAL(0, aduLength(b, 6));    // header incomplete
  TEST_ASSERT_EQUAL(0, aduLength(b, 11));   // PDU incomplete
  TEST_ASSERT_EQUAL(12, aduLength(b, 12));
  b[2] = 1;                                 // protocol id != 0
  TEST_ASSERT_EQUAL(-1, aduLength(b, 12));
  b[2] = 0;
  b[5] = 1;                                 // length 1: no function code
  TEST_ASSERT_EQUAL(-1, aduLength(b, 12));
}

static void test_read_point_high_first() {
  fillPoint(g_slots[0]);
  uint8_t q[12], r[kMaxAdu];
  const size_t n = handle(q, req(q, 4, 0, 14), image(), Identity{}, r);
  TEST_ASSERT_EQUAL(9 + 28, n);
  TEST_ASSERT_EQUAL_HEX8(0x12, r[0]);  // transaction id echoed
  TEST_ASSERT_EQUAL_HEX8(0x34, r[1]);
  TEST_ASSERT_EQUAL(31, r[5]);         // length = unit + fc + count + 28
  TEST_ASSERT_EQUAL(1, r[6]);          // unit id echoed
  TEST_ASSERT_EQUAL(4, r[7]);
  TEST_ASSERT_EQUAL(28, r[8]);
  TEST_ASSERT_EQUAL_HEX16(0x4302, reg(r, 0));  // 130.8
  TEST_ASSERT_EQUAL_HEX16(0xCCCD, reg(r, 1));
  TEST_ASSERT_EQUAL_HEX16(0x3D9D, reg(r, 2));  // 0.077
  TEST_ASSERT_EQUAL_HEX16(0xB22D, reg(r, 3));
  TEST_ASSERT_EQUAL_HEX16(0x7FC0, reg(r, 4));  // power: NaN
  TEST_ASSERT_EQUAL_HEX16(0x0000, reg(r, 5));
  TEST_ASSERT_EQUAL_HEX16(0x4148, reg(r, 6));  // 12.5
  TEST_ASSERT_EQUAL_HEX16(uint16_t(-71), reg(r, 10));
  TEST_ASSERT_EQUAL_HEX16(kStUsed | kStValue | kStFresh, reg(r, 11));  // not stale
  TEST_ASSERT_EQUAL(0, reg(r, 12));             // age 120 s
  TEST_ASSERT_EQUAL(120, reg(r, 13));
}

static void test_word_order_low_first() {
  fillPoint(g_slots[0]);
  uint8_t q[12], r[kMaxAdu];
  handle(q, req(q, 4, 0, 2), image(true), Identity{}, r);
  TEST_ASSERT_EQUAL_HEX16(0xCCCD, reg(r, 0));
  TEST_ASSERT_EQUAL_HEX16(0x4302, reg(r, 1));
  handle(q, req(q, 3, kSystemBase + 16, 2), image(true), Identity{}, r);  // test pattern 1234.5
  TEST_ASSERT_EQUAL_HEX16(0x5000, reg(r, 0));
  TEST_ASSERT_EQUAL_HEX16(0x449A, reg(r, 1));
  handle(q, req(q, 4, kSystemBase + 8, 1), image(true), Identity{}, r);
  TEST_ASSERT_TRUE(reg(r, 0) & kSysLowFirst);
}

static void test_holding_equals_input() {
  fillPoint(g_slots[1]);
  uint8_t q[12], a[kMaxAdu], b[kMaxAdu];
  const size_t na = handle(q, req(q, 4, 100, 36), image(), Identity{}, a);
  const size_t nb = handle(q, req(q, 3, 100, 36), image(), Identity{}, b);
  TEST_ASSERT_EQUAL(na, nb);
  TEST_ASSERT_EQUAL_MEMORY(a + 9, b + 9, na - 9);
  TEST_ASSERT_EQUAL_HEX16(0x4302, reg(a, 0));  // slot 2 starts at address 100
  TEST_ASSERT_EQUAL_HEX16(0x05F5, reg(a, 16));  // meter number 99999901 = 0x05F5E09D
  TEST_ASSERT_EQUAL_HEX16(0xE09D, reg(a, 17));
}

static void test_unused_slot_and_stale() {
  uint8_t q[12], r[kMaxAdu];
  handle(q, req(q, 4, 300, 14), image(), Identity{}, r);  // slot 4: free
  TEST_ASSERT_EQUAL_HEX16(0x7FC0, reg(r, 0));
  TEST_ASSERT_EQUAL_HEX16(0x8000, reg(r, 10));  // RSSI -32768
  TEST_ASSERT_EQUAL(0, reg(r, 11));             // status 0 = slot free
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, reg(r, 12));  // age unknown
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, reg(r, 13));
  fillPoint(g_slots[0]);
  g_slots[0].last_ms = 5000000 - 4000000;  // 4000 s > 3600 s
  handle(q, req(q, 4, 11, 1), image(), Identity{}, r);
  TEST_ASSERT_TRUE(reg(r, 0) & kStStale);
  g_slots[0].seen = false;  // restored reading without reception time
  handle(q, req(q, 4, 11, 3), image(), Identity{}, r);
  TEST_ASSERT_TRUE(reg(r, 0) & kStStale);
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, reg(r, 1));
}

static void test_exceptions() {
  uint8_t q[12], r[kMaxAdu];
  size_t n = handle(q, req(q, 6, 0, 1), image(), Identity{}, r);  // write single register
  TEST_ASSERT_EQUAL(9, n);
  TEST_ASSERT_EQUAL_HEX8(0x86, r[7]);
  TEST_ASSERT_EQUAL(kExIllegalFunction, r[8]);
  TEST_ASSERT_EQUAL(3, r[5]);
  handle(q, req(q, 4, 0, 126), image(), Identity{}, r);
  TEST_ASSERT_EQUAL(kExIllegalValue, r[8]);
  handle(q, req(q, 4, 0, 0), image(), Identity{}, r);
  TEST_ASSERT_EQUAL(kExIllegalValue, r[8]);
  handle(q, req(q, 4, kMaxSlots * kSlotStride, 1), image(), Identity{}, r);  // beyond the slots
  TEST_ASSERT_EQUAL(kExIllegalAddress, r[8]);
  handle(q, req(q, 4, kSystemBase + 90, 20), image(), Identity{}, r);  // runs past the system block
  TEST_ASSERT_EQUAL(kExIllegalAddress, r[8]);
  handle(q, req(q, 4, 1500, 100), image(), Identity{}, r);  // last slot complete: ok
  TEST_ASSERT_EQUAL(4, r[7]);
  handle(q, req(q, 4, 0xFFF0, 125), image(), Identity{}, r);  // wraps around 0xFFFF
  TEST_ASSERT_EQUAL(kExIllegalAddress, r[8]);
}

static void test_system_block() {
  uint8_t q[12], r[kMaxAdu];
  handle(q, req(q, 4, kSystemBase, 18), image(), Identity{}, r);
  TEST_ASSERT_EQUAL(kLayoutVersion, reg(r, 0));
  TEST_ASSERT_EQUAL(1, reg(r, 1));
  TEST_ASSERT_EQUAL(kMaxSlots, reg(r, 2));
  TEST_ASSERT_EQUAL(kSlotStride, reg(r, 3));
  TEST_ASSERT_EQUAL(1, reg(r, 11));
  TEST_ASSERT_EQUAL_HEX16(0x449A, reg(r, 16));
  TEST_ASSERT_EQUAL_HEX16(0x5000, reg(r, 17));
}

static void test_device_identification() {
  const uint8_t q[] = {0, 1, 0, 0, 0, 5, 1, 0x2B, 0x0E, 0x01, 0x00};
  uint8_t r[kMaxAdu];
  Identity id;
  id.product = "heltec_v4";
  id.revision = "1.0.0";
  const size_t n = handle(q, sizeof(q), image(), id, r);
  TEST_ASSERT_EQUAL_HEX8(0x2B, r[7]);
  TEST_ASSERT_EQUAL(3, r[13]);  // three objects
  TEST_ASSERT_EQUAL(0, r[14]);  // object 0: vendor
  TEST_ASSERT_EQUAL(10, r[15]);
  TEST_ASSERT_EQUAL_MEMORY("wMBusScope", r + 16, 10);
  TEST_ASSERT_EQUAL(n - 6, size_t(r[4] << 8 | r[5]));
}

static void test_scaled_int() {
  int32_t v;
  int16_t s;
  TEST_ASSERT_TRUE(scaledInt(130800, -3, 1, v, s));
  TEST_ASSERT_EQUAL(130800, v);
  TEST_ASSERT_EQUAL(-3, s);
  TEST_ASSERT_TRUE(scaledInt(77, 3, 1, v, s));  // 77 x 10^3: plain integer
  TEST_ASSERT_EQUAL(77000, v);
  TEST_ASSERT_EQUAL(0, s);
  TEST_ASSERT_TRUE(scaledInt(123456789012LL, -6, 1, v, s));  // too fine: resolution dropped
  TEST_ASSERT_EQUAL(1234567890, v);
  TEST_ASSERT_EQUAL(-4, s);
  TEST_ASSERT_TRUE(scaledInt(3600, 0, 1 / 3.6, v, s));  // 3600 MJ = 1000 kWh
  TEST_ASSERT_EQUAL(1000000000, v);
  TEST_ASSERT_EQUAL(-6, s);
}

static void test_normalise() {
  double f;
  uint16_t u;
  TEST_ASSERT_TRUE(normaliseReading("m³", f, u));
  TEST_ASSERT_EQUAL(kUnitM3, u);
  TEST_ASSERT_TRUE(normaliseReading("MJ", f, u));
  TEST_ASSERT_EQUAL(kUnitKWh, u);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, float(1 / 3.6), float(f));
  TEST_ASSERT_FALSE(normaliseReading("bar", f, u));
  TEST_ASSERT_EQUAL(kUnitUnknown, u);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.5f, float(normalisePower("W", 1500)));
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.2f, float(normaliseFlow("m³/min", 0.02)));
  TEST_ASSERT_TRUE(isnan(normaliseFlow("kg/h", 1)));
  TEST_ASSERT_EQUAL_UINT32(99999901u, meterNumber("99999901"));
  TEST_ASSERT_EQUAL_UINT32(kNoUInt32, meterNumber("9999990A"));
}

#include <Arduino.h>
void setup() {
  delay(2000);
  UNITY_BEGIN();
  RUN_TEST(test_adu_length);
  RUN_TEST(test_read_point_high_first);
  RUN_TEST(test_word_order_low_first);
  RUN_TEST(test_holding_equals_input);
  RUN_TEST(test_unused_slot_and_stale);
  RUN_TEST(test_exceptions);
  RUN_TEST(test_system_block);
  RUN_TEST(test_device_identification);
  RUN_TEST(test_scaled_int);
  RUN_TEST(test_normalise);
  UNITY_END();
}
void loop() {}
