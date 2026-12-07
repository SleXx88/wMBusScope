#pragma once
// IPv4 / network configuration validation. Pure C++ (no Arduino), unit tested.
// Addresses are host-order uint32_t (a.b.c.d -> a<<24 | b<<16 | c<<8 | d).

#include <stddef.h>
#include <stdint.h>

namespace netutil {

bool parseIPv4(const char* s, uint32_t& out);       // strict dotted quad, no leading '+', 0..255
void formatIPv4(uint32_t ip, char out[16]);
bool isContiguousMask(uint32_t mask);                // e.g. 255.255.255.0; excludes 0 and /31,/32
int prefixFromMask(uint32_t mask);                   // -1 if not contiguous
uint32_t maskFromPrefix(int prefix);                 // prefix 1..30

enum class StaticIpError : uint8_t {
  Ok = 0,
  BadIp,
  BadMask,
  IpIsNetworkAddress,
  IpIsBroadcast,
  BadGateway,
  GatewayNotInSubnet,
  GatewayEqualsIp,
  BadDns,
  ReservedAddress,   // 0.x, 127.x, multicast, 255.255.255.255
};
const char* toString(StaticIpError e);

// Validates a static IPv4 configuration. dns1/dns2 may be 0 (= not set).
StaticIpError validateStatic(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns1, uint32_t dns2);

// True if the two subnets overlap.
bool subnetsOverlap(uint32_t a_ip, uint32_t a_mask, uint32_t b_ip, uint32_t b_mask);

// SSID: 1..32 bytes. WPA2 passphrase: 8..63 printable ASCII (or empty = open).
bool validSsid(const char* s);
bool validWpaPassphrase(const char* s, bool allow_empty);
// Hostname: RFC 1123 label, 1..32 chars, [a-z0-9-], not starting/ending with '-'.
bool validHostname(const char* s);

// Captive portal of the setup WLAN: answers every A query with `ip`, other
// types with "no record". Queries come from an open WLAN: everything is bounds
// checked (the Arduino DNSServer copies the name without a limit). Returns the
// length of the answer, 0 = ignore the packet. The answer never exceeds
// qlen + 16 bytes; q and out may not overlap.
constexpr size_t kDnsMaxQuery = 512;
size_t dnsCaptiveReply(const uint8_t* q, size_t qlen, uint32_t ip, uint8_t* out, size_t cap);

}  // namespace netutil
