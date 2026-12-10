#include "backup_crypto.h"

#include <esp_random.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <new>
#include <string.h>

#include "wmbus_crypto.h"  // secureZero

namespace backup {
namespace {
const uint8_t kMagic[8] = {'W', 'M', 'B', 'S', 'E', 'N', 'C', '1'};

void putU32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}
}  // namespace

struct Cipher::Impl {
  mbedtls_aes_context aes;
  mbedtls_md_context_t mac;
  uint8_t header[kHeaderLen];
  uint8_t counter[16];
  uint8_t stream[16];
  size_t off = 0;
  bool ready = false;   // keys derived
  bool active = false;  // MAC running (until finish/verify)

  // Derives the keys from the passphrase and the header (salt, iterations).
  bool setup(const char* passphrase, const uint8_t hdr[kHeaderLen]) {
    const uint32_t iter = getU32(hdr + 12);
    if (hdr[8] != 1 || iter < kMinIterations || iter > kMaxIterations) return false;
    memcpy(header, hdr, kHeaderLen);
    const mbedtls_md_info_t* sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    mbedtls_md_context_t kdf;
    mbedtls_md_init(&kdf);
    uint8_t keys[64];
    bool ok = mbedtls_md_setup(&kdf, sha, 1) == 0 &&
              mbedtls_pkcs5_pbkdf2_hmac(&kdf, reinterpret_cast<const unsigned char*>(passphrase), strlen(passphrase),
                                        header + 16, 16, iter, sizeof(keys), keys) == 0;
    mbedtls_md_free(&kdf);
    ok = ok && mbedtls_aes_setkey_enc(&aes, keys, 256) == 0;
    ok = ok && mbedtls_md_setup(&mac, sha, 1) == 0 && mbedtls_md_hmac_starts(&mac, keys + 32, 32) == 0;
    wmbus::secureZero(keys, sizeof(keys));
    ready = ok;
    return ok && restart();
  }
  // Counter and MAC back to the start (keys stay).
  bool restart() {
    if (!ready) return false;
    memcpy(counter, header + 32, 16);
    off = 0;
    active = mbedtls_md_hmac_reset(&mac) == 0 && mbedtls_md_hmac_update(&mac, header, kHeaderLen) == 0;
    return active;
  }
};

bool validPassphrase(const char* p) {
  if (!p) return false;
  const size_t n = strlen(p);
  if (n < kMinPassphrase || n > kMaxPassphrase) return false;
  for (size_t i = 0; i < n; ++i)
    if (p[i] < 0x20 || p[i] > 0x7E) return false;
  return true;
}

bool looksEncrypted(const uint8_t* data, size_t len) { return len >= sizeof(kMagic) && !memcmp(data, kMagic, sizeof(kMagic)); }

Cipher::Cipher() : d_(new (std::nothrow) Impl()) {
  if (!d_) return;
  mbedtls_aes_init(&d_->aes);
  mbedtls_md_init(&d_->mac);
}

Cipher::~Cipher() {
  if (!d_) return;
  mbedtls_aes_free(&d_->aes);
  mbedtls_md_free(&d_->mac);
  wmbus::secureZero(d_, sizeof(Impl));
  delete d_;
}

bool Cipher::beginEncrypt(const char* passphrase, uint8_t header[kHeaderLen], uint32_t iterations) {
  if (!d_ || !validPassphrase(passphrase)) return false;
  memset(header, 0, kHeaderLen);
  memcpy(header, kMagic, sizeof(kMagic));
  header[8] = 1;
  putU32(header + 12, iterations);
  esp_fill_random(header + 16, 32);  // salt + nonce
  encrypting_ = true;
  return d_->setup(passphrase, header);
}

bool Cipher::beginDecrypt(const char* passphrase, const uint8_t header[kHeaderLen]) {
  if (!d_ || !passphrase || !looksEncrypted(header, kHeaderLen)) return false;
  encrypting_ = false;
  return d_->setup(passphrase, header);
}

bool Cipher::rewind() { return d_ && !encrypting_ && d_->restart(); }

void Cipher::update(uint8_t* data, size_t len) {
  if (!d_ || !d_->active || len == 0) return;
  if (!encrypting_) mbedtls_md_hmac_update(&d_->mac, data, len);  // MAC over the ciphertext
  mbedtls_aes_crypt_ctr(&d_->aes, len, &d_->off, d_->counter, d_->stream, data, data);
  if (encrypting_) mbedtls_md_hmac_update(&d_->mac, data, len);
}

void Cipher::finish(uint8_t tag[kTagLen]) {
  memset(tag, 0, kTagLen);
  if (d_ && d_->active) mbedtls_md_hmac_finish(&d_->mac, tag);
  if (d_) d_->active = false;
}

bool Cipher::verify(const uint8_t tag[kTagLen]) {
  if (!d_ || !d_->active) return false;
  uint8_t mine[kTagLen];
  mbedtls_md_hmac_finish(&d_->mac, mine);
  d_->active = false;
  uint8_t diff = 0;
  for (size_t i = 0; i < kTagLen; ++i) diff |= static_cast<uint8_t>(mine[i] ^ tag[i]);
  wmbus::secureZero(mine, sizeof(mine));
  return diff == 0;
}

}  // namespace backup
