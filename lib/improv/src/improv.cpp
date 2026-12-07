#include "improv.h"

#include <string.h>

namespace improv {
namespace {

constexpr char kMagic[] = "IMPROV";
constexpr size_t kMagicLen = 6;
constexpr uint8_t kVersion = 1;

uint8_t sum(const uint8_t* b, size_t n) {
  uint8_t s = 0;
  for (size_t i = 0; i < n; ++i) s = static_cast<uint8_t>(s + b[i]);
  return s;
}

// Length-prefixed string; advances pos. false: too long, does not fit, or NUL inside.
bool takeString(const uint8_t* d, size_t n, size_t& pos, char* out, size_t cap) {
  if (pos >= n) return false;
  const size_t len = d[pos++];
  if (len > n - pos || len >= cap || memchr(d + pos, 0, len)) return false;
  memcpy(out, d + pos, len);
  out[len] = 0;
  pos += len;
  return true;
}

size_t finish(uint8_t* out, Type t, size_t data_len) {
  memcpy(out, kMagic, kMagicLen);
  out[6] = kVersion;
  out[7] = static_cast<uint8_t>(t);
  out[8] = static_cast<uint8_t>(data_len);
  out[kHeader + data_len] = sum(out, kHeader + data_len);
  return kHeader + data_len + 1;
}

}  // namespace

bool isPacket(const uint8_t* b, size_t n) { return n >= kMagicLen && memcmp(b, kMagic, kMagicLen) == 0; }

size_t packetLength(const uint8_t* b, size_t n) { return n < kHeader ? 0 : kHeader + b[8] + 1; }

bool parse(const uint8_t* b, size_t n, Request& out) {
  out = Request{};
  if (!isPacket(b, n) || packetLength(b, n) != n) return false;
  if (b[6] != kVersion || b[7] != static_cast<uint8_t>(Type::RpcCommand) || sum(b, n - 1) != b[n - 1]) return false;
  const uint8_t* d = b + kHeader;
  const size_t len = b[8];
  if (len < 2 || d[1] != len - 2) {
    out.error = Error::InvalidRpc;
    return true;
  }
  out.command = d[0];
  switch (static_cast<Command>(d[0])) {
    case Command::WifiSettings: {
      size_t pos = 2;
      if (!takeString(d, len, pos, out.ssid, sizeof(out.ssid)) || !out.ssid[0] ||
          !takeString(d, len, pos, out.pass, sizeof(out.pass)))
        out.error = Error::InvalidRpc;
      break;
    }
    case Command::RequestState:
    case Command::DeviceInfo:
    case Command::ScanNetworks: break;
    default: out.error = Error::UnknownRpc;
  }
  return true;
}

size_t buildByte(uint8_t* out, size_t cap, Type t, uint8_t value) {
  if (cap < kHeader + 2) return 0;
  out[kHeader] = value;
  return finish(out, t, 1);
}

size_t buildResult(uint8_t* out, size_t cap, uint8_t command, const char* const* strings, size_t count) {
  size_t n = 2;
  for (size_t i = 0; i < count; ++i) n += 1 + strlen(strings[i]);
  if (n > 255 || cap < kHeader + n + 1) return 0;
  uint8_t* d = out + kHeader;
  *d++ = command;
  *d++ = static_cast<uint8_t>(n - 2);
  for (size_t i = 0; i < count; ++i) {
    const size_t l = strlen(strings[i]);
    *d++ = static_cast<uint8_t>(l);
    memcpy(d, strings[i], l);
    d += l;
  }
  return finish(out, Type::RpcResult, n);
}

}  // namespace improv
