#pragma once
// Minimal SMTP client (RFC 5321) for report mails: implicit TLS (465),
// STARTTLS (587) or plain (25, local relays only, no login). TLS via mbedtls
// with the server certificate checked against the embedded Mozilla root CA
// bundle (tools/gen_ca_bundle.py) unless the user turned verification off.
//
// Runs only in the transient mail sender task (core 0, priority 1); never
// called from the radio/processor path. Needs about 45 KB heap during a TLS
// session (mbedtls 16 KB in/out buffers): checked before connecting.

#include <stddef.h>
#include <stdint.h>

namespace mail {

enum class Security : uint8_t { None = 0, StartTls = 1, Tls = 2 };

struct SmtpParams {
  const char* host;
  uint16_t port;
  Security security;
  bool verify;            // check the server certificate (TLS modes)
  const char* user;       // "" = no login
  const char* pass;
  const char* from;       // envelope and header address
  const char* from_name;  // display name ("" = none)
  const char* to[3];
  size_t n_to;
  const char* helo;       // own host name for EHLO
};

struct SmtpResult {
  bool ok = false;
  const char* code = nullptr;  // static string, see smtp_client.cpp
  char detail[96] = {0};       // server reply or reason (never credentials)
  uint32_t duration_ms = 0;
  bool tls = false;
  bool cert_verified = false;
};

// Text sink for the message body (UTF-8). The client base64-encodes it.
class Writer {
 public:
  virtual ~Writer() = default;
  virtual void write(const char* s, size_t n) = 0;
  void print(const char* s);
  void printf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  // HTML-escaped text
  void text(const char* s);
};

// Produces the body twice: html=false (text/plain) and html=true (text/html).
using BodyFn = void (*)(Writer& w, bool html, void* ctx);

bool smtpSend(const SmtpParams& p, const char* subject, BodyFn body, void* ctx, SmtpResult& r);

// Byte-addressable heap required before a TLS session is attempted
// (MALLOC_CAP_8BIT; the IRAM heap region does not count). mbedtls allocates
// two 16.7 KB record buffers plus ~12 KB for the handshake; below this the
// attempt is refused instead of risking out-of-memory aborts elsewhere.
constexpr uint32_t kTlsMinFreeHeap = 60 * 1024;
constexpr uint32_t kTlsMinBlock = 34 * 1024;

}  // namespace mail
