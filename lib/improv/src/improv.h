#pragma once
// Improv Serial (https://www.improv-wifi.com/serial/): WLAN setup over USB from
// the browser. Packet format only, pure C++ (no Arduino), unit tested; the
// state handling is in src/api/improv_serial.cpp.
//
// Packet: "IMPROV" version(1) type length data[length] checksum, where the
// checksum is the sum of all bytes before it. It shares the port with the JSON
// lines: those start with '{', a packet with 'I'.

#include <stddef.h>
#include <stdint.h>

namespace improv {

constexpr size_t kHeader = 9;                        // up to and including the length
constexpr size_t kMaxPacket = kHeader + 255 + 1;

enum class Type : uint8_t { CurrentState = 1, ErrorState = 2, RpcCommand = 3, RpcResult = 4 };
enum class State : uint8_t { Ready = 2, Provisioning = 3, Provisioned = 4 };
enum class Error : uint8_t { None = 0, InvalidRpc = 1, UnknownRpc = 2, UnableToConnect = 3, Unknown = 0xFF };
enum class Command : uint8_t { Invalid = 0, WifiSettings = 1, RequestState = 2, DeviceInfo = 3, ScanNetworks = 4 };

// The first n bytes of a line are (the start of) a packet.
bool isPacket(const uint8_t* b, size_t n);
// Total length of the packet, 0 while the header is incomplete.
size_t packetLength(const uint8_t* b, size_t n);

struct Request {
  Error error = Error::None;  // != None: answer with this error
  uint8_t command = 0;
  char ssid[33] = {0};
  char pass[64] = {0};
};
// b holds a complete packet. Returns false if it has to be ignored (wrong
// checksum or version, or not a command).
bool parse(const uint8_t* b, size_t n, Request& out);

// Packet builders, return the length (0 if out is too small or the data too long).
size_t buildByte(uint8_t* out, size_t cap, Type t, uint8_t value);
size_t buildResult(uint8_t* out, size_t cap, uint8_t command, const char* const* strings, size_t count);

}  // namespace improv
