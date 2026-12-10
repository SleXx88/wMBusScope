#pragma once
// Encryption of configuration backups (D65). Only the encrypted backup holds
// secrets (AES keys of the meters, WLAN, MQTT and mail passwords).
//
// Container (all integers little endian):
//   magic "WMBSENC1" (8) | kdf 1 = PBKDF2-HMAC-SHA256 (1) | 0 0 0 (3) |
//   iterations (4) | salt (16) | nonce (16) | ciphertext (n) | tag (32)
// The passphrase gives 64 bytes via PBKDF2: AES-256 key | HMAC key.
// Ciphertext = AES-256-CTR (initial counter block = nonce) of the plain
// backup (JSON lines). tag = HMAC-SHA256 over header and ciphertext
// (encrypt-then-MAC). A wrong passphrase and a damaged file both fail the tag
// check; nothing is applied before the whole file has been checked.
// Same format in tools/wmbusscope.py (backup decrypt) and test/test_backup.

#include <stddef.h>
#include <stdint.h>

namespace backup {

constexpr size_t kHeaderLen = 48;
constexpr size_t kTagLen = 32;
constexpr uint32_t kIterations = 20000;  // 4.1 s ESP32-S3, 4.8 s ESP32 (measured, docs/dev/TEST_REPORT.md)
constexpr uint32_t kMinIterations = 1000, kMaxIterations = 1000000;
constexpr size_t kMinPassphrase = 8, kMaxPassphrase = 64;

// Printable ASCII, kMinPassphrase..kMaxPassphrase characters.
bool validPassphrase(const char* p);
// The data starts with the container magic.
bool looksEncrypted(const uint8_t* data, size_t len);

class Cipher {
 public:
  Cipher();
  ~Cipher();
  Cipher(const Cipher&) = delete;
  Cipher& operator=(const Cipher&) = delete;

  // Encryption: new salt and nonce (hardware RNG), writes the header.
  bool beginEncrypt(const char* passphrase, uint8_t header[kHeaderLen], uint32_t iterations = kIterations);
  // Decryption: reads the header. False = not a container / unsupported.
  bool beginDecrypt(const char* passphrase, const uint8_t header[kHeaderLen]);
  // Decryption: back to the start of the ciphertext with the same keys (a
  // second pass without a second key derivation).
  bool rewind();
  // Encrypt or decrypt in place, any length, in order.
  void update(uint8_t* data, size_t len);
  // Encryption: the tag to append.
  void finish(uint8_t tag[kTagLen]);
  // Decryption: compares with the stored tag (constant time).
  bool verify(const uint8_t tag[kTagLen]);

 private:
  struct Impl;
  Impl* d_;
  bool encrypting_ = false;
};

}  // namespace backup
