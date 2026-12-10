#pragma once
// TLS client connection over lwIP sockets and mbedTLS, shared by the e-mail
// client and the online update check. Certificates are checked against the
// embedded CA bundle (Mozilla roots via certifi, tools/gen_ca_bundle.py).
// Blocking with timeouts: call only from tasks that may wait (loop task, own
// worker task), never from the radio path. A session needs ~45 KB heap.

#include <Arduino.h>
#include <errno.h>
#include <esp_timer.h>
#include <fcntl.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <string.h>

#include "fw_features.h"

#if MS_FEATURE_TLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>

extern "C" {
esp_err_t arduino_esp_crt_bundle_attach(void* conf);
void arduino_esp_crt_bundle_set(const uint8_t* x509_bundle);
}
// Embedded by platformio.ini (board_build.embed_files).
extern const uint8_t ca_bundle_start[] asm("_binary_src_mail_x509_crt_bundle_bin_start");
#endif

namespace tls {

constexpr uint32_t kIoTimeoutS = 15;
constexpr uint32_t kConnectTimeoutMs = 10000;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

#if MS_FEATURE_TLS
inline int netSend(void* ctx, const unsigned char* buf, size_t len) {
  const int fd = *static_cast<int*>(ctx);
  const int r = lwip_send(fd, buf, len, 0);
  if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_NET_SEND_FAILED;
  return r;
}

inline int netRecv(void* ctx, unsigned char* buf, size_t len) {
  const int fd = *static_cast<int*>(ctx);
  const int r = lwip_recv(fd, buf, len, 0);
  if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_NET_RECV_FAILED;
  return r;  // 0 = closed by peer
}
#endif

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
#if !MS_FEATURE_TLS
  const char* startTls(const char*, bool, char* detail, size_t dcap) {
    snprintf(detail, dcap, "this firmware has no TLS (fw_features.h)");
    return "not_built";
  }
#else
  const char* startTls(const char* host, bool verify, char* detail, size_t dcap) {
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&conf_);
    mbedtls_ctr_drbg_init(&drbg_);
    mbedtls_entropy_init(&entropy_);
    tls_init_ = true;
    static const char pers[] = "wmbusscope_tls";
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
#endif

  bool write(const char* s, size_t n) {
    while (n) {
      int r;
#if MS_FEATURE_TLS
      if (tls_) {
        r = mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(s), n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
      } else
#endif
      {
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
#if MS_FEATURE_TLS
        if (tls_) {
          do {
            r = mbedtls_ssl_read(&ssl_, reinterpret_cast<unsigned char*>(rbuf_), sizeof(rbuf_));
          } while (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE);
        } else
#endif
        {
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

  // Up to cap bytes (buffered data first). 0 = closed by peer, <0 = error/timeout.
  int readSome(uint8_t* out, size_t cap) {
    if (rpos_ < rlen_) {
      size_t n = rlen_ - rpos_;
      if (n > cap) n = cap;
      memcpy(out, rbuf_ + rpos_, n);
      rpos_ += n;
      return static_cast<int>(n);
    }
    int r;
#if MS_FEATURE_TLS
    if (tls_) {
      do {
        r = mbedtls_ssl_read(&ssl_, out, cap);
      } while (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE);
      if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) r = 0;
    } else
#endif
    {
      r = lwip_recv(fd_, out, cap, 0);
    }
    return r;
  }

  void close() {
#if MS_FEATURE_TLS
    if (tls_init_) {
      if (tls_) mbedtls_ssl_close_notify(&ssl_);
      mbedtls_ssl_free(&ssl_);
      mbedtls_ssl_config_free(&conf_);
      mbedtls_ctr_drbg_free(&drbg_);
      mbedtls_entropy_free(&entropy_);
      tls_init_ = tls_ = false;
    }
#endif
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
#if MS_FEATURE_TLS
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config conf_;
  mbedtls_ctr_drbg_context drbg_;
  mbedtls_entropy_context entropy_;
#endif
  char rbuf_[256];
  size_t rpos_ = 0, rlen_ = 0;
};

}  // namespace tls
