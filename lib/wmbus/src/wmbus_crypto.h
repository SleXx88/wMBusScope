#pragma once
// Decryption of the user's OWN telegrams with a legitimately provided,
// device specific AES-128 key (CLAUDE.md §5). Nothing here searches keys or
// works around access protection: without the key nothing is decrypted.
//
// Supported:
//  * EN 13757-7 / OMS security mode 5 (AES-128-CBC, IV = M + A + 8 x ACC)
//    for short (0x7A) and long (0x72) TPL headers. Success is verified by the
//    two 0x2F filler bytes at the start of the decrypted data.
//  * QUNDIS walk-by block (record 0D FF 5F, header byte 4 = 0x35): the same
//    AES-128-CBC mode 5 scheme with ACC = block byte 2 (layout per
//    wmbusmeters driver qwaterv2, verified with its public test telegrams).
//  * Security mode 7 (OMS security profile B, EN 13757-7 9.6.3, 1.3.0 beta):
//    AES-128-CBC with IV 0 and an ephemeral key Kenc = CMAC(key, 00 || AFL
//    message counter || ID || 07 x 7), ID from the long TPL header if present,
//    else from the link layer. If the AFL carries an AES-CMAC, it is checked
//    first with Kmac (derivation constant 01); then 2F 2F must follow.
//    Other key derivations (CFG extension bits 5..4 != 1) are unsupported.
//  * ELL AES-128-CTR (CI 0x8D/0x8F, ENC = 1).
// Detected but not decrypted (reported as unsupported): modes 1..4, 6, 8..13.
//
// Portable software AES-128 (no heap, no platform crypto) so that the same
// code runs in the unit tests; ~1 ms for a full 240 byte telegram on the
// ESP32 at most, executed in the processor task (never in the radio task).
// Key material is only held in caller provided buffers and wiped after use.

#include <stddef.h>
#include <stdint.h>

#include "wmbus_header.h"

namespace wmbus {

struct Aes128 {
  uint8_t rk[176];
};
void aesExpandKey(Aes128& ctx, const uint8_t key[16]);
void aesEncryptBlock(const Aes128& ctx, const uint8_t in[16], uint8_t out[16]);
void aesDecryptBlock(const Aes128& ctx, const uint8_t in[16], uint8_t out[16]);
// In place; len must be a multiple of 16.
bool aesCbcDecrypt(const uint8_t key[16], const uint8_t iv[16], uint8_t* buf, size_t len);
void secureZero(void* p, size_t n);
// AES-CMAC (RFC 4493) over the concatenation of `count` parts.
struct CmacPart {
  const uint8_t* p;
  size_t n;
};
void aesCmac(const uint8_t key[16], const CmacPart* parts, size_t count, uint8_t out[16]);

enum class Security : uint8_t {
  None = 0,        // not encrypted
  Encrypted,       // encrypted, no key available
  Decrypted,       // decrypted with the stored key, plausibility check ok
  DecryptFailed,   // key present but check failed (wrong key or damaged)
  Unsupported,     // encrypted with a method wMBusScope does not implement
  Unknown,         // security information not interpretable
  Scrambled,       // Diehl PRIOS: scrambled, read for own meters only (D61)
  Descrambled,     // Diehl PRIOS of an own meter, descrambled and plausible
};
const char* toString(Security s);
// Stored as uint8_t (scanner::DeviceEntry, MeterStats default 5 = Unknown).
static_assert(static_cast<int>(Security::Unknown) == 5, "Security values are stored");

// Determine the security state and, if `key` is given and the method is
// supported, decrypt `data` in place (sets h.decrypted). `data` is the
// CRC-stripped telegram, `h` its parsed header.
Security decryptTelegram(uint8_t* data, size_t len, Header& h, const uint8_t* key);

// Diehl/Sappel IZAR PRIOS (h.diehl_prios): descramble the payload in place
// with the publicly known Diehl default keys (LFSR, facts from wmbusmeters
// decodeDiehlLfsr). Call it for own meters only: wMBusScope does not read
// other people's PRIOS meters (D61). Returns true and sets h.prios_plain if the
// check byte matched; otherwise the data is left unchanged.
bool descramblePrios(uint8_t* data, size_t len, Header& h);

// Security state without key and without modifying the data.
Security securityOf(const uint8_t* data, size_t len, const Header& h);

}  // namespace wmbus
