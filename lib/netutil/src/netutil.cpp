#include "netutil.h"

#include <stdio.h>
#include <string.h>

namespace netutil {

bool parseIPv4(const char* s, uint32_t& out) {
  if (s == nullptr) return false;
  uint32_t ip = 0;
  int parts = 0;
  const char* p = s;
  while (parts < 4) {
    if (*p < '0' || *p > '9') return false;
    uint32_t v = 0;
    int digits = 0;
    const char* start = p;
    while (*p >= '0' && *p <= '9') {
      v = v * 10 + static_cast<uint32_t>(*p - '0');
      if (++digits > 3 || v > 255) return false;
      ++p;
    }
    if (digits > 1 && *start == '0') return false;  // no leading zeros (octal ambiguity)
    ip = (ip << 8) | v;
    ++parts;
    if (parts < 4) {
      if (*p != '.') return false;
      ++p;
    }
  }
  if (*p != '\0') return false;
  out = ip;
  return true;
}

void formatIPv4(uint32_t ip, char out[16]) {
  snprintf(out, 16, "%u.%u.%u.%u", static_cast<unsigned>((ip >> 24) & 0xFF), static_cast<unsigned>((ip >> 16) & 0xFF),
           static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>(ip & 0xFF));
}

int prefixFromMask(uint32_t mask) {
  const uint32_t inv = ~mask;
  if ((inv & (inv + 1)) != 0) return -1;  // ones must be contiguous from MSB
  int n = 0;
  for (uint32_t m = mask; m & 0x80000000u; m <<= 1) ++n;
  return n;
}

bool isContiguousMask(uint32_t mask) {
  const int p = prefixFromMask(mask);
  return p >= 1 && p <= 30;
}

uint32_t maskFromPrefix(int prefix) {
  if (prefix <= 0 || prefix > 32) return 0;
  return prefix == 32 ? 0xFFFFFFFFu : ~((1u << (32 - prefix)) - 1u);
}

const char* toString(StaticIpError e) {
  switch (e) {
    case StaticIpError::Ok: return "ok";
    case StaticIpError::BadIp: return "bad_ip";
    case StaticIpError::BadMask: return "bad_mask";
    case StaticIpError::IpIsNetworkAddress: return "ip_is_network_address";
    case StaticIpError::IpIsBroadcast: return "ip_is_broadcast";
    case StaticIpError::BadGateway: return "bad_gateway";
    case StaticIpError::GatewayNotInSubnet: return "gateway_not_in_subnet";
    case StaticIpError::GatewayEqualsIp: return "gateway_equals_ip";
    case StaticIpError::BadDns: return "bad_dns";
    case StaticIpError::ReservedAddress: return "reserved_address";
  }
  return "unknown";
}

static bool reserved(uint32_t ip) {
  const uint32_t a = ip >> 24;
  return a == 0 || a == 127 || a >= 224;
}

StaticIpError validateStatic(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns1, uint32_t dns2) {
  if (ip == 0) return StaticIpError::BadIp;
  if (reserved(ip)) return StaticIpError::ReservedAddress;
  if (!isContiguousMask(mask)) return StaticIpError::BadMask;
  const uint32_t host = ip & ~mask;
  if (host == 0) return StaticIpError::IpIsNetworkAddress;
  if (host == (~mask)) return StaticIpError::IpIsBroadcast;
  if (gw == 0 || reserved(gw)) return StaticIpError::BadGateway;
  if ((gw & mask) != (ip & mask)) return StaticIpError::GatewayNotInSubnet;
  const uint32_t gw_host = gw & ~mask;
  if (gw_host == 0 || gw_host == ~mask) return StaticIpError::BadGateway;
  if (gw == ip) return StaticIpError::GatewayEqualsIp;
  if (dns1 != 0 && reserved(dns1)) return StaticIpError::BadDns;
  if (dns2 != 0 && reserved(dns2)) return StaticIpError::BadDns;
  return StaticIpError::Ok;
}

bool subnetsOverlap(uint32_t a_ip, uint32_t a_mask, uint32_t b_ip, uint32_t b_mask) {
  const uint32_t m = a_mask & b_mask;  // the shorter prefix decides
  return (a_ip & m) == (b_ip & m);
}

bool validSsid(const char* s) {
  if (s == nullptr) return false;
  const size_t n = strlen(s);
  return n >= 1 && n <= 32;
}

bool validWpaPassphrase(const char* s, bool allow_empty) {
  if (s == nullptr) return allow_empty;
  const size_t n = strlen(s);
  if (n == 0) return allow_empty;
  if (n < 8 || n > 63) return false;
  for (size_t i = 0; i < n; ++i)
    if (s[i] < 0x20 || s[i] > 0x7E) return false;
  return true;
}

bool validHostname(const char* s) {
  if (s == nullptr) return false;
  const size_t n = strlen(s);
  if (n < 1 || n > 32 || s[0] == '-' || s[n - 1] == '-') return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}

size_t dnsCaptiveReply(const uint8_t* q, size_t qlen, uint32_t ip, uint8_t* out, size_t cap) {
  constexpr size_t kHdr = 12;
  if (q == nullptr || qlen < kHdr + 5 || qlen > kDnsMaxQuery) return 0;
  // Standard query (QR = 0, opcode 0) with exactly one question.
  if ((q[2] & 0xF8) != 0 || q[4] != 0 || q[5] != 1) return 0;
  size_t pos = kHdr;
  while (pos < qlen && q[pos] != 0) {
    if (q[pos] > 63) return 0;  // compression pointers do not occur in a question
    pos += 1 + q[pos];
  }
  if (pos - kHdr > 254 || pos + 5 > qlen) return 0;
  const size_t question_end = pos + 5;  // zero label, type, class
  const bool a = q[pos + 1] == 0 && q[pos + 2] == 1 && q[pos + 3] == 0 && q[pos + 4] == 1;
  const size_t total = question_end + (a ? 16 : 0);
  if (total > cap) return 0;
  memcpy(out, q, question_end);
  out[2] = static_cast<uint8_t>(0x84 | (q[2] & 0x01));  // response, authoritative, RD copied
  out[3] = 0;                                           // no error
  out[6] = 0;
  out[7] = a ? 1 : 0;
  memset(out + 8, 0, 4);  // no authority and additional records (EDNS is dropped)
  if (a) {
    const uint8_t rr[16] = {0xC0, kHdr, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, static_cast<uint8_t>(ip >> 24),
                            static_cast<uint8_t>(ip >> 16), static_cast<uint8_t>(ip >> 8), static_cast<uint8_t>(ip)};
    memcpy(out + question_end, rr, sizeof(rr));
  }
  return total;
}

}  // namespace netutil
