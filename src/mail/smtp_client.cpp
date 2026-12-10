#include "smtp_client.h"
#include "fw_version.h"

#include <Arduino.h>
#include "fw_features.h"
#if MS_FEATURE_TLS
#include <WiFiClientSecure.h>  // links the Arduino copy of esp_crt_bundle
#endif

#include "core/tls_conn.h"
#include <errno.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <fcntl.h>
#include <memory>
#include <new>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>


namespace mail {

namespace {

using tls::Conn;
using tls::nowMs;

struct Caps {
  bool starttls = false, auth_plain = false, auth_login = false;
};

// Reads a (multi-line) reply. Returns the code, 0 on I/O error. The last
// line's text goes to `last` (sanitised); EHLO capabilities to caps.
int reply(Conn& c, char* last, size_t cap, Caps* caps = nullptr) {
  static char line[256];
  for (;;) {
    if (!c.readLine(line, sizeof(line))) return 0;
    if (strlen(line) < 3) return 0;
    const int code = atoi(line);
    if (caps && strlen(line) > 4) {
      const char* t = line + 4;
      if (!strncasecmp(t, "STARTTLS", 8)) caps->starttls = true;
      if (!strncasecmp(t, "AUTH", 4)) {
        for (const char* p = t + 4; *p; ++p) {
          if (!strncasecmp(p, "PLAIN", 5)) caps->auth_plain = true;
          if (!strncasecmp(p, "LOGIN", 5)) caps->auth_login = true;
        }
      }
    }
    if (line[3] != '-') {
      size_t k = 0;
      for (const char* p = line; *p && k + 1 < cap; ++p) last[k++] = (*p >= 0x20 && *p < 0x7F) ? *p : '?';
      last[k] = 0;
      return code;
    }
  }
}

void b64(const char* in, size_t n, char* out, size_t cap) {
  size_t olen = 0;
  if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(out), cap, &olen,
                            reinterpret_cast<const unsigned char*>(in), n) != 0)
    olen = 0;
  out[olen] = 0;
}

// RFC 2047 encoded word for non-ASCII header text.
void encodedWord(const char* s, char* out, size_t cap) {
  bool ascii = true;
  for (const char* p = s; *p; ++p)
    if (static_cast<unsigned char>(*p) >= 0x80 || *p == '"' || *p == '\\') ascii = false;
  if (ascii) {
    strlcpy(out, s, cap);
    return;
  }
  char b[160];
  b64(s, strnlen(s, 110), b, sizeof(b));
  snprintf(out, cap, "=?UTF-8?B?%s?=", b);
}

// Streams base64 lines (76 characters) to the connection.
class B64Writer : public Writer {
 public:
  explicit B64Writer(Conn& c) : c_(c) {}
  void write(const char* s, size_t n) override {
    while (n--) {
      in_[k_++] = static_cast<unsigned char>(*s++);
      if (k_ == 57) flushLine();
    }
  }
  bool finish() {
    if (k_) flushLine();
    return ok_;
  }

 private:
  void flushLine() {
    char out[80];
    size_t olen = 0;
    mbedtls_base64_encode(reinterpret_cast<unsigned char*>(out), sizeof(out) - 2, &olen, in_, k_);
    out[olen++] = '\r';
    out[olen++] = '\n';
    ok_ = ok_ && c_.write(out, olen);
    k_ = 0;
  }
  Conn& c_;
  unsigned char in_[57];
  size_t k_ = 0;
  bool ok_ = true;
};

bool expect(Conn& c, int want, int want2, SmtpResult& r, const char* code, Caps* caps = nullptr) {
  const int got = reply(c, r.detail, sizeof(r.detail), caps);
  if (got == want || (want2 && got == want2)) return true;
  r.code = got == 0 ? "timeout" : code;
  if (got == 0) strlcpy(r.detail, "no reply from server", sizeof(r.detail));
  return false;
}

}  // namespace

void Writer::print(const char* s) { write(s, strlen(s)); }

void Writer::printf(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  const int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n > 0) write(buf, static_cast<size_t>(n) < sizeof(buf) ? static_cast<size_t>(n) : sizeof(buf) - 1);
}

void Writer::text(const char* s) {
  for (const char* p = s; *p; ++p) {
    switch (*p) {
      case '<': write("&lt;", 4); break;
      case '>': write("&gt;", 4); break;
      case '&': write("&amp;", 5); break;
      case '"': write("&quot;", 6); break;
      default: write(p, 1);
    }
  }
}

bool smtpSend(const SmtpParams& p, const char* subject, BodyFn body, void* ctx, SmtpResult& r) {
  r = SmtpResult{};
  const uint32_t t0 = nowMs();
#if !MS_FEATURE_TLS
  if (p.security != Security::None) {
    r.code = "not_built";
    snprintf(r.detail, sizeof(r.detail), "this firmware has no TLS: security none to a server in the LAN");
    return false;
  }
#endif
  if (p.security != Security::None &&
      (heap_caps_get_free_size(MALLOC_CAP_8BIT) < kTlsMinFreeHeap ||
       heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < kTlsMinBlock)) {
    r.code = "low_memory";
    snprintf(r.detail, sizeof(r.detail), "TLS needs %u KB RAM (block %u KB), free %u KB (block %u KB)",
             static_cast<unsigned>(kTlsMinFreeHeap / 1024), static_cast<unsigned>(kTlsMinBlock / 1024),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024));
    return false;
  }
  // mbedtls contexts are large: keep them off the sender task's stack.
  std::unique_ptr<Conn> cp(new (std::nothrow) Conn());
  if (!cp) {
    r.code = "low_memory";
    return false;
  }
  Conn& c = *cp;
  static char cmd[240];
  auto fail = [&](const char* code, const char* detail) {
    r.code = code;
    if (detail) strlcpy(r.detail, detail, sizeof(r.detail));
    r.duration_ms = nowMs() - t0;
    return false;
  };
  if (const char* e = c.open(p.host, p.port)) return fail(e, nullptr);
  if (p.security == Security::Tls)
    if (const char* e = c.startTls(p.host, p.verify, r.detail, sizeof(r.detail))) return fail(e, nullptr);
  if (!expect(c, 220, 0, r, "smtp_error")) return fail(r.code, nullptr);
  Caps caps;
  snprintf(cmd, sizeof(cmd), "EHLO %s\r\n", p.helo && *p.helo ? p.helo : "wmbusscope");
  if (!c.write(cmd) || !expect(c, 250, 0, r, "smtp_error", &caps)) return fail(r.code, nullptr);
  if (p.security == Security::StartTls) {
    if (!caps.starttls) return fail("starttls_unavailable", "server does not offer STARTTLS");
    if (!c.write("STARTTLS\r\n") || !expect(c, 220, 0, r, "smtp_error")) return fail(r.code, nullptr);
    if (const char* e = c.startTls(p.host, p.verify, r.detail, sizeof(r.detail))) return fail(e, nullptr);
    caps = Caps{};
    if (!c.write(cmd) || !expect(c, 250, 0, r, "smtp_error", &caps)) return fail(r.code, nullptr);
  }
  r.tls = c.tls();
  r.cert_verified = c.verified();
  if (p.user && *p.user) {
    if (!c.tls()) return fail("tls_required", "login only over TLS");
    char b[200];
    if (caps.auth_plain || !caps.auth_login) {
      char raw[140];
      const size_t ul = strnlen(p.user, 64), pl = strnlen(p.pass, 64);
      raw[0] = 0;
      memcpy(raw + 1, p.user, ul);
      raw[1 + ul] = 0;
      memcpy(raw + 2 + ul, p.pass, pl);
      b64(raw, 2 + ul + pl, b, sizeof(b));
      memset(raw, 0, sizeof(raw));
      snprintf(cmd, sizeof(cmd), "AUTH PLAIN %s\r\n", b);
      memset(b, 0, sizeof(b));
      const bool sent = c.write(cmd);
      memset(cmd, 0, sizeof(cmd));
      if (!sent || !expect(c, 235, 0, r, "auth_failed")) return fail(r.code, nullptr);
    } else {
      if (!c.write("AUTH LOGIN\r\n") || !expect(c, 334, 0, r, "auth_failed")) return fail(r.code, nullptr);
      b64(p.user, strnlen(p.user, 64), b, sizeof(b));
      strlcat(b, "\r\n", sizeof(b));
      if (!c.write(b) || !expect(c, 334, 0, r, "auth_failed")) return fail(r.code, nullptr);
      b64(p.pass, strnlen(p.pass, 64), b, sizeof(b));
      strlcat(b, "\r\n", sizeof(b));
      const bool sent = c.write(b);
      memset(b, 0, sizeof(b));
      if (!sent || !expect(c, 235, 0, r, "auth_failed")) return fail(r.code, nullptr);
    }
  }
  snprintf(cmd, sizeof(cmd), "MAIL FROM:<%s>\r\n", p.from);
  if (!c.write(cmd) || !expect(c, 250, 0, r, "sender_rejected")) return fail(r.code, nullptr);
  for (size_t i = 0; i < p.n_to; ++i) {
    snprintf(cmd, sizeof(cmd), "RCPT TO:<%s>\r\n", p.to[i]);
    if (!c.write(cmd) || !expect(c, 250, 251, r, "recipient_rejected")) return fail(r.code, nullptr);
  }
  if (!c.write("DATA\r\n") || !expect(c, 354, 0, r, "smtp_error")) return fail(r.code, nullptr);

  // ---- header ----
  char hb[260], enc[200];
  bool ok = true;
  time_t now = time(nullptr);
  struct tm g;
  gmtime_r(&now, &g);
  strftime(hb, sizeof(hb), "Date: %a, %d %b %Y %H:%M:%S +0000\r\n", &g);
  ok = ok && c.write(hb);
  if (p.from_name && *p.from_name) {
    encodedWord(p.from_name, enc, sizeof(enc));
    const bool quote = enc[0] != '=';
    snprintf(hb, sizeof(hb), quote ? "From: \"%s\" <%s>\r\n" : "From: %s <%s>\r\n", enc, p.from);
  } else {
    snprintf(hb, sizeof(hb), "From: <%s>\r\n", p.from);
  }
  ok = ok && c.write(hb);
  ok = ok && c.write("To: ");
  for (size_t i = 0; i < p.n_to; ++i) {
    snprintf(hb, sizeof(hb), "%s<%s>", i ? ", " : "", p.to[i]);
    ok = ok && c.write(hb);
  }
  ok = ok && c.write("\r\n");
  encodedWord(subject, enc, sizeof(enc));
  snprintf(hb, sizeof(hb), "Subject: %s\r\n", enc);
  ok = ok && c.write(hb);
  const uint32_t rnd = esp_random();
  snprintf(hb, sizeof(hb), "Message-ID: <%08lx.%08lx@%s>\r\n", static_cast<unsigned long>(now),
           static_cast<unsigned long>(rnd), p.helo && *p.helo ? p.helo : "wmbusscope");
  ok = ok && c.write(hb);
  char boundary[32];
  snprintf(boundary, sizeof(boundary), "ms-%08lx", static_cast<unsigned long>(esp_random()));
  snprintf(hb, sizeof(hb),
           "MIME-Version: 1.0\r\nX-Mailer: wMBusScope " MS_FW_VERSION
           "\r\nContent-Type: multipart/alternative; boundary=\"%s\"\r\n\r\n",
           boundary);
  ok = ok && c.write(hb);
  for (int part = 0; part < 2 && ok; ++part) {
    snprintf(hb, sizeof(hb), "--%s\r\nContent-Type: text/%s; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n",
             boundary, part ? "html" : "plain");
    ok = ok && c.write(hb);
    B64Writer w(c);
    body(w, part == 1, ctx);
    ok = w.finish() && ok;
  }
  snprintf(hb, sizeof(hb), "--%s--\r\n.\r\n", boundary);
  ok = ok && c.write(hb);
  if (!ok) return fail("connection_lost", "connection lost while sending");
  if (!expect(c, 250, 0, r, "message_rejected")) return fail(r.code, nullptr);
  c.write("QUIT\r\n");
  r.ok = true;
  r.code = nullptr;
  r.duration_ms = nowMs() - t0;
  return true;
}

}  // namespace mail
