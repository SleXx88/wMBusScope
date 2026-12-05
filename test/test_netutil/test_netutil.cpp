// Unit tests for lib/netutil (IPv4 / network configuration validation).
#include <unity.h>

#include "../flash_wear_stub.h"

#include "netutil.h"

using namespace netutil;

static uint32_t ip(const char* s) {
  uint32_t v = 0;
  TEST_ASSERT_TRUE_MESSAGE(parseIPv4(s, v), s);
  return v;
}

void test_parse_valid() {
  TEST_ASSERT_EQUAL_HEX32(0xC0A8B214, ip("192.168.178.20"));
  TEST_ASSERT_EQUAL_HEX32(0x00000000, ip("0.0.0.0"));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, ip("255.255.255.255"));
  char b[16];
  formatIPv4(0x0A000001, b);
  TEST_ASSERT_EQUAL_STRING("10.0.0.1", b);
}

void test_parse_invalid() {
  uint32_t v;
  const char* bad[] = {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.-4", "01.2.3.4", "1.2.3.4 ", " 1.2.3.4",
                       "1..3.4", "a.b.c.d", "1.2.3.4/24", "1234.1.1.1"};
  for (const char* s : bad) TEST_ASSERT_FALSE_MESSAGE(parseIPv4(s, v), s);
  TEST_ASSERT_FALSE(parseIPv4(nullptr, v));
}

void test_masks() {
  TEST_ASSERT_EQUAL(24, prefixFromMask(ip("255.255.255.0")));
  TEST_ASSERT_EQUAL(-1, prefixFromMask(ip("255.0.255.0")));
  TEST_ASSERT_TRUE(isContiguousMask(ip("255.255.252.0")));
  TEST_ASSERT_FALSE(isContiguousMask(ip("255.255.255.255")));  // /32 not usable for a host
  TEST_ASSERT_FALSE(isContiguousMask(0));
  TEST_ASSERT_EQUAL_HEX32(ip("255.255.255.0"), maskFromPrefix(24));
}

void test_static_ok() {
  TEST_ASSERT_EQUAL(StaticIpError::Ok, validateStatic(ip("192.168.178.50"), ip("255.255.255.0"),
                                                      ip("192.168.178.1"), ip("192.168.178.1"), 0));
}

void test_static_errors() {
  const uint32_t m = ip("255.255.255.0");
  TEST_ASSERT_EQUAL(StaticIpError::IpIsNetworkAddress, validateStatic(ip("192.168.1.0"), m, ip("192.168.1.1"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::IpIsBroadcast, validateStatic(ip("192.168.1.255"), m, ip("192.168.1.1"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::GatewayNotInSubnet, validateStatic(ip("192.168.1.5"), m, ip("192.168.2.1"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::GatewayEqualsIp, validateStatic(ip("192.168.1.5"), m, ip("192.168.1.5"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::BadMask, validateStatic(ip("192.168.1.5"), ip("255.0.255.0"), ip("192.168.1.1"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::ReservedAddress, validateStatic(ip("127.0.0.5"), m, ip("127.0.0.1"), 0, 0));
  TEST_ASSERT_EQUAL(StaticIpError::BadDns, validateStatic(ip("192.168.1.5"), m, ip("192.168.1.1"), ip("224.0.0.1"), 0));
  TEST_ASSERT_EQUAL(StaticIpError::BadGateway, validateStatic(ip("192.168.1.5"), m, ip("192.168.1.255"), 0, 0));
}

void test_overlap() {
  TEST_ASSERT_TRUE(subnetsOverlap(ip("192.168.4.1"), ip("255.255.255.0"), ip("192.168.4.77"), ip("255.255.255.0")));
  TEST_ASSERT_FALSE(subnetsOverlap(ip("192.168.4.1"), ip("255.255.255.0"), ip("192.168.178.2"), ip("255.255.255.0")));
  TEST_ASSERT_TRUE(subnetsOverlap(ip("192.168.4.1"), ip("255.255.255.0"), ip("192.168.0.2"), ip("255.255.0.0")));
}

void test_strings() {
  TEST_ASSERT_TRUE(validSsid("MeinWLAN"));
  TEST_ASSERT_FALSE(validSsid(""));
  TEST_ASSERT_FALSE(validSsid("123456789012345678901234567890123"));
  TEST_ASSERT_TRUE(validWpaPassphrase("12345678", false));
  TEST_ASSERT_FALSE(validWpaPassphrase("1234567", false));
  TEST_ASSERT_TRUE(validWpaPassphrase("", true));
  TEST_ASSERT_FALSE(validWpaPassphrase("", false));
  TEST_ASSERT_TRUE(validHostname("meterscope"));
  TEST_ASSERT_TRUE(validHostname("meter-scope2"));
  TEST_ASSERT_FALSE(validHostname("-meter"));
  TEST_ASSERT_FALSE(validHostname("Meter"));
  TEST_ASSERT_FALSE(validHostname("meter_scope"));
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_parse_valid);
  RUN_TEST(test_parse_invalid);
  RUN_TEST(test_masks);
  RUN_TEST(test_static_ok);
  RUN_TEST(test_static_errors);
  RUN_TEST(test_overlap);
  RUN_TEST(test_strings);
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
