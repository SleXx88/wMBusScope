// Unit tests for lib/improv (Improv Serial packets) and the captive DNS answer
// in lib/netutil. All vectors are synthetic.
#include <string.h>
#include <unity.h>

#include "../flash_wear_stub.h"

#include "improv.h"
#include "netutil.h"

void setUp() {}
void tearDown() {}

static size_t packet(uint8_t* b, uint8_t type, const uint8_t* data, size_t n) {
  memcpy(b, "IMPROV\x01", 7);
  b[7] = type;
  b[8] = static_cast<uint8_t>(n);
  memcpy(b + 9, data, n);
  uint8_t s = 0;
  for (size_t i = 0; i < 9 + n; ++i) s = static_cast<uint8_t>(s + b[i]);
  b[9 + n] = s;
  return 10 + n;
}

void test_detect() {
  const uint8_t* json = reinterpret_cast<const uint8_t*>("{\"cmd\":\"ping\"}");
  TEST_ASSERT_FALSE(improv::isPacket(json, 14));
  const uint8_t* p = reinterpret_cast<const uint8_t*>("IMPROV\x01\x03\x0a");
  TEST_ASSERT_FALSE(improv::isPacket(p, 5));
  TEST_ASSERT_TRUE(improv::isPacket(p, 6));
  TEST_ASSERT_EQUAL(0, improv::packetLength(p, 8));
  TEST_ASSERT_EQUAL(9 + 10 + 1, improv::packetLength(p, 9));  // the length byte may be a line feed
}

void test_wifi_settings() {
  uint8_t b[improv::kMaxPacket];
  const uint8_t d[] = {1, 15, 4, 'T', 'e', 's', 't', 9, 'g', 'e', 'h', 'e', 'i', 'm', '1', '2', '3'};
  const size_t n = packet(b, 3, d, sizeof(d));
  improv::Request r;
  TEST_ASSERT_TRUE(improv::parse(b, n, r));
  TEST_ASSERT_EQUAL(static_cast<int>(improv::Error::None), static_cast<int>(r.error));
  TEST_ASSERT_EQUAL(1, r.command);
  TEST_ASSERT_EQUAL_STRING("Test", r.ssid);
  TEST_ASSERT_EQUAL_STRING("geheim123", r.pass);
  b[n - 1]++;  // checksum
  TEST_ASSERT_FALSE(improv::parse(b, n, r));
}

static improv::Error errorOf(const uint8_t* d, size_t len) {
  uint8_t b[improv::kMaxPacket];
  const size_t n = packet(b, 3, d, len);
  improv::Request r;
  TEST_ASSERT_TRUE(improv::parse(b, n, r));
  return r.error;
}

void test_malformed() {
  using E = improv::Error;
  const uint8_t ssid_beyond[] = {1, 3, 200, 'a', 'b'};
  TEST_ASSERT_TRUE(errorOf(ssid_beyond, sizeof(ssid_beyond)) == E::InvalidRpc);
  const uint8_t no_pass[] = {1, 3, 2, 'a', 'b'};
  TEST_ASSERT_TRUE(errorOf(no_pass, sizeof(no_pass)) == E::InvalidRpc);
  const uint8_t empty_ssid[] = {1, 2, 0, 0};
  TEST_ASSERT_TRUE(errorOf(empty_ssid, sizeof(empty_ssid)) == E::InvalidRpc);
  const uint8_t nul[] = {1, 5, 3, 'a', 0, 'b', 0};
  TEST_ASSERT_TRUE(errorOf(nul, sizeof(nul)) == E::InvalidRpc);
  const uint8_t wrong_len[] = {2, 5};
  TEST_ASSERT_TRUE(errorOf(wrong_len, sizeof(wrong_len)) == E::InvalidRpc);
  const uint8_t one = 2;
  TEST_ASSERT_TRUE(errorOf(&one, 1) == E::InvalidRpc);
  const uint8_t unknown[] = {77, 0};
  TEST_ASSERT_TRUE(errorOf(unknown, sizeof(unknown)) == E::UnknownRpc);
  uint8_t ssid33[2 + 1 + 33 + 1] = {1, 35, 33};
  memset(ssid33 + 3, 'x', 33);
  TEST_ASSERT_TRUE(errorOf(ssid33, sizeof(ssid33)) == E::InvalidRpc);
  uint8_t ok[2 + 1 + 32 + 1 + 63] = {1, 97, 32};
  memset(ok + 3, 'x', 32);
  ok[35] = 63;
  memset(ok + 36, 'y', 63);
  TEST_ASSERT_TRUE(errorOf(ok, sizeof(ok)) == E::None);
  // Not a command: ignored.
  uint8_t b[32];
  const uint8_t st = 2;
  improv::Request r;
  TEST_ASSERT_FALSE(improv::parse(b, packet(b, 1, &st, 1), r));
}

void test_build() {
  uint8_t b[64];
  size_t n = improv::buildByte(b, sizeof(b), improv::Type::CurrentState, 2);
  const uint8_t want[] = {'I', 'M', 'P', 'R', 'O', 'V', 1, 1, 1, 2, 0xE2};  // 0x1DD + 5
  TEST_ASSERT_EQUAL(sizeof(want), n);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, b, n);
  const char* s[] = {"ab", "", "c"};
  n = improv::buildResult(b, sizeof(b), 4, s, 3);
  TEST_ASSERT_EQUAL(9 + 2 + 3 + 1 + 2 + 1, n);
  const uint8_t data[] = {4, 6, 2, 'a', 'b', 0, 1, 'c'};
  TEST_ASSERT_EQUAL(sizeof(data), b[8]);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(data, b + 9, sizeof(data));
  TEST_ASSERT_EQUAL(12, improv::buildResult(b, sizeof(b), 4, nullptr, 0));  // end of the WLAN list
  TEST_ASSERT_EQUAL(0, improv::buildResult(b, 12, 4, s, 3));
}

// ---- captive DNS
static const uint8_t kQuery[] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0, 2, 'a', 'b', 2, 'd', 'e', 0, 0, 1, 0, 1};

void test_dns_answer() {
  uint8_t out[64];
  const size_t n = netutil::dnsCaptiveReply(kQuery, sizeof(kQuery), 0xC0A80401, out, sizeof(out));
  TEST_ASSERT_EQUAL(sizeof(kQuery) + 16, n);
  TEST_ASSERT_EQUAL_HEX8(0x12, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x85, out[2]);
  TEST_ASSERT_EQUAL(1, out[7]);
  const uint8_t ip[] = {192, 168, 4, 1};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(ip, out + n - 4, 4);
  uint8_t q[sizeof(kQuery)];
  memcpy(q, kQuery, sizeof(q));
  q[20] = 28;  // AAAA: answer without a record
  TEST_ASSERT_EQUAL(sizeof(kQuery), netutil::dnsCaptiveReply(q, sizeof(q), 0xC0A80401, out, sizeof(out)));
  TEST_ASSERT_EQUAL(0, out[7]);
}

void test_dns_malformed() {
  uint8_t out[netutil::kDnsMaxQuery + 16], q[600];
  for (size_t n = 0; n < sizeof(kQuery); ++n)
    TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(kQuery, n, 1, out, sizeof(out)));
  memcpy(q, kQuery, sizeof(kQuery));
  q[12] = 63;  // label beyond the packet
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, sizeof(kQuery), 1, out, sizeof(out)));
  q[12] = 0xC0;  // pointer
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, sizeof(kQuery), 1, out, sizeof(out)));
  memcpy(q, kQuery, sizeof(kQuery));
  q[2] = 0x81;  // an answer, not a query
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, sizeof(kQuery), 1, out, sizeof(out)));
  q[2] = 1;
  q[5] = 2;  // two questions
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, sizeof(kQuery), 1, out, sizeof(out)));
  // Name without an end
  memcpy(q, kQuery, 12);
  memset(q + 12, 1, sizeof(q) - 12);
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, 512, 1, out, sizeof(out)));
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(q, 600, 1, out, sizeof(out)));
  TEST_ASSERT_EQUAL(0, netutil::dnsCaptiveReply(kQuery, sizeof(kQuery), 1, out, sizeof(kQuery) + 15));
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_detect);
  RUN_TEST(test_wifi_settings);
  RUN_TEST(test_malformed);
  RUN_TEST(test_build);
  RUN_TEST(test_dns_answer);
  RUN_TEST(test_dns_malformed);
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
