#include "smtp_client.h"

#include <Arduino.h>
#include <WiFiClientSecure.h>  // links the Arduino copy of esp_crt_bundle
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

extern "C" {
esp_err_t arduino_esp_crt_bundle_attach(void* conf);
void arduino_esp_crt_bundle_set(const uint8_t* x509_bundle);
}
// Embedded by platformio.ini (board_build.embed_files).
extern const uint8_t ca_bundle_start[] asm("_binary_src_mail_x509_crt_bundle_bin_start");

namespace mail {

namespace {

constexpr uint32_t kIoTimeoutS = 15;
constexpr uint32_t kConnectTimeoutMs = 10000;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

int netSend(void* ctx, const unsigned char* buf, size_t len) {
  const int fd = *static_cast<int*>(ctx);
  const int r = lwip_send(fd, buf, len, 0);
  if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_NET_SEND_FAILED;
  return r;
}

int netRecv(void* ctx, unsigned char* buf, size_t len) {
  const int fd = *static_cast<int*>(ctx);
  const int r = lwip_recv(fd, buf, len, 0);
  if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_NET_RECV_FAILED;
  return r;  // 0 = closed by peer
}

class Conn {
 public:
  ~Conn() { close(); }

  const char* open(const char* host, uint16_t port) {
    struct addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = nullptr;
    char ps[8];
    snprintf(ps, sizeof(ps), "%u", port);
    if (lwip_getaddrinfo(host, ps, &hints, &res) != 0 || !res) return "dns_failed";
    fd_ = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd_ < 0) {
      lwip_freeaddrinfo(res);
      return "connect_failed";
    }
    // connect with timeout (non-blocking + select)
    const int fl = lwip_fcntl(fd_, F_GETFL, 0);
    lwip_fcntl(fd_, F_SETFL, fl | O_NONBLOCK);
    int r = lwip_connect(fd_, res->ai_addr, res->ai_addrlen);
    lwip_freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) return "connect_failed";
    if (r < 0) {
      fd_set w;
      FD_ZERO(&w);
      FD_SET(fd_, &w);
      struct timeval tv = {static_cast<time_t>(kConnectTimeoutMs / 1000), 0};
      if (lwip_select(fd_ + 1, nullptr, &w, nullptr, &tv) <= 0) return "connect_timeout";
      int err = 0;
      socklen_t el = sizeof(err);
      lwip_getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &el);
      if (err) return "connect_failed";
    }
    lwip_fcntl(fd_, F_SETFL, fl & ~O_NONBLOCK);
    struct timeval to = {static_cast<time_t>(kIoTimeoutS), 0};
    lwip_setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof(to));
    lwip_setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof(to));
    return nullptr;
  }

  // Upgrade to TLS. Returns nullptr or an error code.
  const char* startTls(const char* host, bool verify, char* detail, size_t dcap) {
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&conf_);
    mbedtls_ctr_drbg_init(&drbg_);
    mbedtls_entropy_init(&entropy_);
    tls_init_ = true;
    static const char pers[] = "wmbusscope_mail";
    if (mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_, reinterpret_cast<const unsigned char*>(pers),
                              sizeof(pers) - 1) != 0)
      return "tls_failed";
    if (mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0)
      return "tls_failed";
    if (verify) {
      static bool bundle_set = false;
      if (!bundle_set) {
        arduino_esp_crt_bundle_set(ca_bundle_start);
        bundle_set = true;
      }
      mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_REQUIRED);
      if (arduino_esp_crt_bundle_attach(&conf_) != ESP_OK) return "tls_failed";
    } else {
      mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_NONE);
    }
    mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
    if (const int e = mbedtls_ssl_setup(&ssl_, &conf_)) {
      snprintf(detail, dcap, "ssl_setup -0x%04X, heap %u, block %u", static_cast<unsigned>(-e),
               static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
      return "low_memory";
    }
    if (mbedtls_ssl_set_hostname(&ssl_, host) != 0) return "tls_failed";
    mbedtls_ssl_set_bio(&ssl_, &fd_, netSend, netRecv, nullptr);
    const uint32_t t0 = nowMs();
    int r;
    while ((r = mbedtls_ssl_handshake(&ssl_)) != 0) {
      if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) break;
      if (nowMs() - t0 > kIoTimeoutS * 1000) {
        r = MBEDTLS_ERR_SSL_TIMEOUT;
        break;
      }
    }
    if (r != 0) {
      const uint32_t flags = mbedtls_ssl_get_verify_result(&ssl_);
      if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED || (verify && flags != 0 && flags != 0xFFFFFFFF)) {
        char vb[64];
        mbedtls_x509_crt_verify_info(vb, sizeof(vb), "", flags);
        vb[strcspn(vb, "\n")] = 0;
        snprintf(detail, dcap, "certificate: %s", vb);
        return "certificate_invalid";
      }
      if (r == MBEDTLS_ERR_SSL_ALLOC_FAILED || r == MBEDTLS_ERR_X509_ALLOC_FAILED || r == -0x0010 /* MPI alloc */) {
        snprintf(detail, dcap, "handshake out of memory (-0x%04X), heap %u, block %u", static_cast<unsigned>(-r),
                 static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMaxAllocHeap()));
        return "low_memory";
      }
      snprintf(detail, dcap, "TLS handshake failed (-0x%04X)", static_cast<unsigned>(-r));
      return r == MBEDTLS_ERR_SSL_TIMEOUT ? "timeout" : "tls_failed";
    }
    tls_ = true;
    verified_ = verify;
    return nullptr;
  }

  bool write(const char* s, size_t n) {
    while (n) {
      int r;
      if (tls_) {
        r = mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(s), n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
      } else {
        r = lwip_send(fd_, s, n, 0);
      }
      if (r <= 0) return false;
      s += r;
      n -= static_cast<size_t>(r);
    }
    return true;
  }
  bool write(const char* s) { return write(s, strlen(s)); }

  // One line without CRLF. False on timeout/close.
  bool readLine(char* out, size_t cap) {
    size_t n = 0;
    for (;;) {
      if (rpos_ >= rlen_) {
        int r;
        if (tls_) {
          do {
            r = mbedtls_ssl_read(&ssl_, reinterpret_cast<unsigned char*>(rbuf_), sizeof(rbuf_));
          } while (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE);
        } else {
          r = lwip_recv(fd_, rbuf_, sizeof(rbuf_), 0);
        }
        if (r <= 0) return false;
        rpos_ = 0;
        rlen_ = static_cast<size_t>(r);
      }
      const char c = rbuf_[rpos_++];
      if (c == '\n') {
        if (n && out[n - 1] == '\r') --n;
        out[n] = 0;
        return true;
      }
      if (n + 1 < cap) out[n++] = c;
    }
  }

  void close() {
    if (tls_init_) {
      if (tls_) mbedtls_ssl_close_notify(&ssl_);
      mbedtls_ssl_free(&ssl_);
      mbedtls_ssl_config_free(&conf_);
      mbedtls_ctr_drbg_free(&drbg_);
      mbedtls_entropy_free(&entropy_);
      tls_init_ = tls_ = false;
    }
    if (fd_ >= 0) {
      lwip_close(fd_);
      fd_ = -1;
    }
    rpos_ = rlen_ = 0;
  }

  bool tls() const { return tls_; }
  bool verified() const { return verified_; }

 private:
  int fd_ = -1;
  bool tls_ = false, tls_init_ = false, verified_ = false;
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config conf_;
  mbedtls_ctr_drbg_context drbg_;
  mbedtls_entropy_context entropy_;
  char rbuf_[256];
  size_t rpos_ = 0, rlen_ = 0;
};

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
