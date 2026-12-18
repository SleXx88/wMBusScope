#include "wmbus_crypto.h"

#include <string.h>

#include "wmbus_frame.h"
#include "wmbus_records.h"

namespace wmbus {

namespace {

// FIPS-197 S-boxes.
constexpr uint8_t kSbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76, 0xca, 0x82, 0xc9,
    0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0, 0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f,
    0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15, 0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07,
    0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75, 0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3,
    0x29, 0xe3, 0x2f, 0x84, 0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58,
    0xcf, 0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8, 0x51, 0xa3,
    0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2, 0xcd, 0x0c, 0x13, 0xec, 0x5f,
    0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73, 0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88,
    0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb, 0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac,
    0x62, 0x91, 0x95, 0xe4, 0x79, 0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a,
    0xae, 0x08, 0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a, 0x70,
    0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e, 0xe1, 0xf8, 0x98, 0x11,
    0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf, 0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42,
    0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

struct InvSbox {
  uint8_t v[256];
  constexpr InvSbox() : v() {
    for (int i = 0; i < 256; ++i) v[kSbox[i]] = static_cast<uint8_t>(i);
  }
};
constexpr InvSbox kInvBox{};  // computed at compile time (flash, thread safe)
const uint8_t* const g_inv = kInvBox.v;

inline uint8_t xt(uint8_t x) { return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1B : 0x00)); }
inline uint8_t mul(uint8_t x, uint8_t y) {
  uint8_t r = 0;
  while (y) {
    if (y & 1) r ^= x;
    x = xt(x);
    y >>= 1;
  }
  return r;
}

void addRoundKey(uint8_t s[16], const uint8_t* k) {
  for (int i = 0; i < 16; ++i) s[i] ^= k[i];
}

constexpr uint16_t kQDS = 0x4493;

// Find the QUNDIS walk-by record (0D FF 5F, 53 bytes) in a CI 0x78 telegram.
struct FindWb {
  size_t off = 0;
  bool found = false;
  size_t eid = 0;  // enhanced identification record (VIF 0x79, 8 bytes)
  bool has_eid = false;
};
bool findWbCb(const Record& r, void* ctx) {
  FindWb& f = *static_cast<FindWb*>(ctx);
  if (r.vif_ext_table == 0 && r.vif == 0x79 && r.vife_count == 0 && r.data_len == 8 && !f.has_eid) {
    f.eid = r.data_offset;
    f.has_eid = true;
  }
  if (r.dif == 0x0D && r.vif_ext_table == 0xFF && r.vife_count >= 1 && (r.vife0 & 0x7F) == 0x5F && r.data_len == 53) {
    f.off = r.data_offset;
    f.found = true;
    return false;
  }
  return true;
}

// `eid` (optional): offset of the enhanced identification record, 0 if none.
bool qdsWalkByBlock(const uint8_t* data, size_t len, const Header& h, size_t& block, size_t* eid = nullptr) {
  if (h.m_field != kQDS || h.tpl != TplType::None || !h.has_tpl_ci) return false;
  const size_t apl = static_cast<size_t>(h.tpl_offset) + 1;
  if (apl >= len) return false;
  FindWb f;
  parseRecords(data + apl, len - apl, findWbCb, &f);
  if (!f.found) return false;
  block = apl + f.off;
  if (eid) *eid = f.has_eid ? apl + f.eid : 0;
  return data[block + 1] == 0x82;
}

Security modeState(const Header& h) {
  if (h.security_mode == 0 || h.encrypted_blocks == 0) return Security::None;
  if (h.security_mode == 5) return Security::Encrypted;
  // Mode 7 needs the AES-CMAC key derivation (CFG extension bits 5..4 = 1)
  // and the message counter from the AFL.
  if (h.security_mode == 7)
    return h.has_cfg_ext && ((h.cfg_ext >> 4) & 0x03) == 1 && h.afl_counter_offset ? Security::Encrypted
                                                                                     : Security::Unsupported;
  // 1..4 (DES/legacy), 6, 8 (AES-CTR + CMAC), 9..13: defined in EN 13757-7 /
  // OMS, not implemented here.
  if (h.security_mode >= 1 && h.security_mode <= 13) return Security::Unsupported;
  return Security::Unknown;
}

}  // namespace

void secureZero(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}

void aesExpandKey(Aes128& c, const uint8_t key[16]) {
  memcpy(c.rk, key, 16);
  uint8_t rcon = 0x01;
  for (int i = 16; i < 176; i += 4) {
    uint8_t t[4] = {c.rk[i - 4], c.rk[i - 3], c.rk[i - 2], c.rk[i - 1]};
    if (i % 16 == 0) {
      const uint8_t a = t[0];
      t[0] = static_cast<uint8_t>(kSbox[t[1]] ^ rcon);
      t[1] = kSbox[t[2]];
      t[2] = kSbox[t[3]];
      t[3] = kSbox[a];
      rcon = xt(rcon);
    }
    for (int j = 0; j < 4; ++j) c.rk[i + j] = static_cast<uint8_t>(c.rk[i - 16 + j] ^ t[j]);
  }
}

void aesEncryptBlock(const Aes128& c, const uint8_t in[16], uint8_t out[16]) {
  uint8_t s[16];
  memcpy(s, in, 16);
  addRoundKey(s, c.rk);
  for (int round = 1; round <= 10; ++round) {
    for (int i = 0; i < 16; ++i) s[i] = kSbox[s[i]];
    uint8_t t[16];  // ShiftRows (column major state)
    for (int col = 0; col < 4; ++col)
      for (int row = 0; row < 4; ++row) t[col * 4 + row] = s[((col + row) % 4) * 4 + row];
    if (round != 10) {
      for (int col = 0; col < 4; ++col) {
        uint8_t* a = t + col * 4;
        const uint8_t a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3];
        a[0] = static_cast<uint8_t>(xt(a0) ^ (xt(a1) ^ a1) ^ a2 ^ a3);
        a[1] = static_cast<uint8_t>(a0 ^ xt(a1) ^ (xt(a2) ^ a2) ^ a3);
        a[2] = static_cast<uint8_t>(a0 ^ a1 ^ xt(a2) ^ (xt(a3) ^ a3));
        a[3] = static_cast<uint8_t>((xt(a0) ^ a0) ^ a1 ^ a2 ^ xt(a3));
      }
    }
    memcpy(s, t, 16);
    addRoundKey(s, c.rk + round * 16);
  }
  memcpy(out, s, 16);
  secureZero(s, sizeof(s));
}

void aesDecryptBlock(const Aes128& c, const uint8_t in[16], uint8_t out[16]) {
  uint8_t s[16];
  memcpy(s, in, 16);
  addRoundKey(s, c.rk + 160);
  for (int round = 9; round >= 0; --round) {
    uint8_t t[16];  // InvShiftRows
    for (int col = 0; col < 4; ++col)
      for (int row = 0; row < 4; ++row) t[((col + row) % 4) * 4 + row] = s[col * 4 + row];
    for (int i = 0; i < 16; ++i) s[i] = g_inv[t[i]];
    addRoundKey(s, c.rk + round * 16);
    if (round != 0) {
      for (int col = 0; col < 4; ++col) {
        uint8_t* a = s + col * 4;
        const uint8_t a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3];
        a[0] = static_cast<uint8_t>(mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9));
        a[1] = static_cast<uint8_t>(mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13));
        a[2] = static_cast<uint8_t>(mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11));
        a[3] = static_cast<uint8_t>(mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14));
      }
    }
  }
  memcpy(out, s, 16);
  secureZero(s, sizeof(s));
}

bool aesCbcDecrypt(const uint8_t key[16], const uint8_t iv[16], uint8_t* buf, size_t len) {
  if (len % 16) return false;
  Aes128 c;
  aesExpandKey(c, key);
  uint8_t prev[16], cur[16];
  memcpy(prev, iv, 16);
  for (size_t o = 0; o < len; o += 16) {
    memcpy(cur, buf + o, 16);
    aesDecryptBlock(c, cur, buf + o);
    for (int i = 0; i < 16; ++i) buf[o + i] ^= prev[i];
    memcpy(prev, cur, 16);
  }
  secureZero(&c, sizeof(c));
  secureZero(prev, sizeof(prev));
  secureZero(cur, sizeof(cur));
  return true;
}

namespace {

// Left shift of a 128 bit value by one, XOR 0x87 if the top bit fell out
// (subkey generation, RFC 4493 2.3).
void cmacDouble(const uint8_t in[16], uint8_t out[16]) {
  const uint8_t carry = in[0] & 0x80;
  for (int i = 0; i < 15; ++i) out[i] = static_cast<uint8_t>((in[i] << 1) | (in[i + 1] >> 7));
  out[15] = static_cast<uint8_t>(in[15] << 1);
  if (carry) out[15] ^= 0x87;
}

}  // namespace

void aesCmac(const uint8_t key[16], const CmacPart* parts, size_t count, uint8_t out[16]) {
  Aes128 c;
  aesExpandKey(c, key);
  uint8_t k1[16], k2[16], x[16] = {0}, b[16];
  aesEncryptBlock(c, x, k1);  // L = AES(K, 0)
  cmacDouble(k1, k1);
  cmacDouble(k1, k2);
  size_t total = 0;
  for (size_t i = 0; i < count; ++i) total += parts[i].n;
  size_t bl = 0;
  for (size_t i = 0; i < count; ++i) {
    for (size_t j = 0; j < parts[i].n; ++j) {
      if (bl == 16) {  // a full block that is not the last one
        for (int k = 0; k < 16; ++k) x[k] ^= b[k];
        aesEncryptBlock(c, x, x);
        bl = 0;
      }
      b[bl++] = parts[i].p[j];
    }
  }
  // Last block: complete -> XOR K1, otherwise pad 80 00.. and XOR K2.
  const uint8_t* sub = k1;
  if (total == 0 || bl < 16) {
    b[bl++] = 0x80;
    while (bl < 16) b[bl++] = 0x00;
    sub = k2;
  }
  for (int k = 0; k < 16; ++k) x[k] ^= static_cast<uint8_t>(b[k] ^ sub[k]);
  aesEncryptBlock(c, x, out);
  secureZero(&c, sizeof(c));
  secureZero(k1, sizeof(k1));
  secureZero(k2, sizeof(k2));
  secureZero(x, sizeof(x));
  secureZero(b, sizeof(b));
}

const char* toString(Security s) {
  switch (s) {
    case Security::None: return "none";
    case Security::Encrypted: return "key_missing";
    case Security::Decrypted: return "decrypted";
    case Security::DecryptFailed: return "decryption_failed";
    case Security::Unsupported: return "method_not_supported";
    case Security::Unknown: return "unknown";
    case Security::Scrambled: return "scrambled";
    case Security::Descrambled: return "descrambled";
  }
  return "unknown";
}

Security securityOf(const uint8_t* d, size_t len, const Header& h) {
  if (!h.valid) return Security::Unknown;
  if (h.decrypted) return Security::Decrypted;
  if (h.diehl_prios) return h.prios_plain ? Security::Descrambled : Security::Scrambled;
  if (h.has_ell && h.ell_encrypted) return h.ell_enc == 1 ? Security::Encrypted : Security::Unsupported;
  switch (h.tpl) {
    case TplType::Short:
    case TplType::Long:
      if (h.security_mode < 0) return Security::Unknown;
      return modeState(h);
    case TplType::None: {
      size_t b = 0;
      if (qdsWalkByBlock(d, len, h, b) && d[b + 4] == 0x35) return Security::Encrypted;
      return Security::None;
    }
    case TplType::Mfct:
      return Security::Unknown;  // proprietary layout: encryption cannot be told from the header
    default:
      return Security::Unknown;
  }
}

namespace {

// ELL AES-128-CTR (EN 13757-4, ENC = 1), used e.g. by Kamstrup in C1 mode.
// Counter block: M(2) A(6) CC SN(4) FN(2) BC, CC without the hop count (0x10)
// and repeated access (0x02) bits (as in wmbusmeters, decrypt_ELL_AES_CTR).
// The payload CRC (first 2 decrypted bytes, CRC over the rest) tells whether
// the key was right; with a wrong key the original bytes are restored.
bool ellCtrApply(uint8_t* d, size_t len, const Header& h, const uint8_t* key) {
  const size_t sn = h.ell_sn_offset, start = h.ell_crc_offset;
  if (sn < 12 || start + 2 > len) return false;
  uint8_t ctr[16], ks[16];
  memcpy(ctr, d + 2, 2);  // M
  memcpy(ctr + 2, d + 4, 6);  // A: ID, version, type
  ctr[8] = d[11] & static_cast<uint8_t>(~0x12);  // CC
  memcpy(ctr + 9, d + sn, 4);
  ctr[13] = ctr[14] = ctr[15] = 0;  // FN, BC
  Aes128 c;
  aesExpandKey(c, key);
  for (size_t o = start; o < len; o += 16) {
    aesEncryptBlock(c, ctr, ks);
    const size_t n = len - o < 16 ? len - o : 16;
    for (size_t i = 0; i < n; ++i) d[o + i] ^= ks[i];
    for (int i = 15; i >= 0; --i)  // big endian counter increment
      if (++ctr[i] != 0) break;
  }
  secureZero(&c, sizeof(c));
  secureZero(ks, sizeof(ks));
  secureZero(ctr, sizeof(ctr));
  return true;
}

bool ellPayloadCrcOk(const uint8_t* d, size_t len, const Header& h) {
  const size_t p = h.ell_crc_offset;
  if (p + 2 > len) return false;
  return crc16(d + p + 2, len - p - 2) == static_cast<uint16_t>(d[p] | (d[p + 1] << 8));
}

Security decryptTpl(uint8_t* d, size_t len, Header& h, const uint8_t* key);

}  // namespace

bool descramblePrios(uint8_t* d, size_t len, Header& h) {
  // Payload from byte 15 on (L C M A CI and 4 header bytes in front). The two
  // default keys are 8 bytes each, used as the XOR of their halves.
  static const uint32_t kKeys[] = {0x39BC8A10u ^ 0xE66D83F8u, 0x51728910u ^ 0xE66D83F8u};
  if (!h.diehl_prios || h.prios_plain || d == nullptr || len < 16 || h.tpl_offset != 10) return false;
  auto be32 = [](const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | p[3];
  };
  // Seed: key XOR (manufacturer + address 0..1) XOR (address 2..3 + version +
  // type) XOR (CI + 3 header bytes), all as on air.
  const uint32_t seed = be32(d + 2) ^ be32(d + 6) ^ be32(d + 10);
  for (const uint32_t k : kKeys) {
    uint32_t key = k ^ seed;
    bool ok = true;
    for (size_t i = 15; i < len; ++i) {
      for (int j = 0; j < 8; ++j) {  // LFSR, taps 1, 2, 11, 31
        const uint32_t bit = ((key >> 1) ^ (key >> 2) ^ (key >> 11) ^ (key >> 31)) & 1u;
        key = (key << 1) | bit;
      }
      const uint8_t b = d[i] ^ static_cast<uint8_t>(key & 0xFF);
      if (i == 15 && b != 0x4B) {  // check byte
        ok = false;
        break;
      }
    }
    if (!ok) continue;
    key = k ^ seed;  // second pass: write
    for (size_t i = 15; i < len; ++i) {
      for (int j = 0; j < 8; ++j) {
        const uint32_t bit = ((key >> 1) ^ (key >> 2) ^ (key >> 11) ^ (key >> 31)) & 1u;
        key = (key << 1) | bit;
      }
      d[i] ^= static_cast<uint8_t>(key & 0xFF);
    }
    h.prios_plain = true;
    return true;
  }
  return false;
}

Security decryptTelegram(uint8_t* d, size_t len, Header& h, const uint8_t* key) {
  const Security s = securityOf(d, len, h);
  if (s != Security::Encrypted || key == nullptr) return s;
  if (h.has_ell && h.ell_encrypted && !h.decrypted) {
    if (!ellCtrApply(d, len, h, key)) return Security::DecryptFailed;
    if (!ellPayloadCrcOk(d, len, h)) {
      ellCtrApply(d, len, h, key);  // CTR is symmetric: restore the original bytes
      return Security::DecryptFailed;
    }
    h.ell_encrypted = false;  // the payload is plain text now (ell_enc keeps the method)
    parseAfterEll(d, len, h, h.ell_crc_offset + 2);
    // An encrypted TPL behind the ELL (rare) is decrypted with the same key.
    if (securityOf(d, len, h) == Security::Encrypted) {
      const Security t = decryptTpl(d, len, h, key);
      if (t != Security::Decrypted) return t;
    }
    h.decrypted = true;
    return Security::Decrypted;
  }
  return decryptTpl(d, len, h, key);
}

namespace {

// Security mode 7 (OMS security profile B). Ephemeral keys from the meter:
// K = CMAC(key, DC || MCR(4) || ID(4) || 07 x 7), DC 00 = Kenc, 01 = Kmac
// (EN 13757-7 9.6.3; input layout as wmbusmeters parseTPLConfig). The AFL
// MAC covers MCL || MCR || [ML] || TPL CI .. end of the telegram. With a
// wrong key the data stays untouched if a MAC is present.
Security decryptMode7(uint8_t* d, size_t len, Header& h, const uint8_t* key) {
  const size_t pos = h.tpl_offset;
  const size_t apl = aplOffset(h);
  const size_t n = static_cast<size_t>(h.encrypted_blocks) * 16;
  const size_t mcr = h.afl_counter_offset;
  if (apl == 0 || n == 0 || apl + n > len || mcr == 0 || mcr + 4 > len) return Security::DecryptFailed;
  uint8_t in[16];
  in[0] = 0x00;
  memcpy(in + 1, d + mcr, 4);
  memcpy(in + 5, h.tpl == TplType::Long ? d + pos + 1 : d + 4, 4);  // ID, LSB first
  memset(in + 9, 0x07, 7);
  uint8_t kenc[16];
  CmacPart part{in, sizeof(in)};
  aesCmac(key, &part, 1, kenc);
  const uint8_t at = h.afl_mcl & 0x0F;
  if (h.afl_mac_offset && h.afl_mac_len && at >= 3 && at <= 7 && h.afl_mac_offset + h.afl_mac_len <= len) {
    uint8_t kmac[16], mac[16];
    in[0] = 0x01;
    aesCmac(key, &part, 1, kmac);
    const CmacPart parts[4] = {
        {&h.afl_mcl, 1},
        {d + mcr, 4},
        {h.afl_ml_offset ? d + h.afl_ml_offset : nullptr, h.afl_ml_offset ? 2u : 0u},
        {d + pos, len - pos},
    };
    aesCmac(kmac, parts, 4, mac);
    uint8_t diff = 0;
    for (size_t i = 0; i < h.afl_mac_len; ++i) diff |= static_cast<uint8_t>(mac[i] ^ d[h.afl_mac_offset + i]);
    secureZero(kmac, sizeof(kmac));
    secureZero(mac, sizeof(mac));
    if (diff) {
      secureZero(kenc, sizeof(kenc));
      secureZero(in, sizeof(in));
      return Security::DecryptFailed;
    }
  }
  // GMAC (type 8) is not checked; the 2F 2F bytes decide then.
  const uint8_t iv[16] = {0};
  aesCbcDecrypt(kenc, iv, d + apl, n);
  secureZero(kenc, sizeof(kenc));
  secureZero(in, sizeof(in));
  if (d[apl] != 0x2F || d[apl + 1] != 0x2F) return Security::DecryptFailed;
  h.decrypted = true;
  return Security::Decrypted;
}

Security decryptTpl(uint8_t* d, size_t len, Header& h, const uint8_t* key) {
  uint8_t iv[16];
  if ((h.tpl == TplType::Short || h.tpl == TplType::Long) && h.security_mode == 7)
    return decryptMode7(d, len, h, key);
  if (h.tpl == TplType::Short || h.tpl == TplType::Long) {  // mode 5
    const size_t pos = h.tpl_offset;
    const size_t apl = aplOffset(h);
    const size_t n = static_cast<size_t>(h.encrypted_blocks) * 16;
    if (apl + n > len) return Security::DecryptFailed;
    if (h.tpl == TplType::Short) {
      memcpy(iv, d + 2, 2);      // M
      memcpy(iv + 2, d + 4, 6);  // A: ID, version, type
    } else {
      memcpy(iv, d + pos + 5, 2);      // TPL M
      memcpy(iv + 2, d + pos + 1, 4);  // TPL ID
      iv[6] = d[pos + 7];              // TPL version
      iv[7] = d[pos + 8];              // TPL type
    }
    memset(iv + 8, h.access_no, 8);
    aesCbcDecrypt(key, iv, d + apl, n);
    secureZero(iv, sizeof(iv));
    if (d[apl] != 0x2F || d[apl + 1] != 0x2F) {
      // Sanxing S34U28 (KPL 01 02) puts a fixed 60 9B where OMS expects the
      // 2F 2F check bytes; the 2F 2F filler at the end of the telegram
      // confirms the key instead (wmbusmeters buggy_sanxing_609B). The
      // marker is replaced by filler so the records parse as usual.
      const bool sanxing = (h.m_field & 0x7FFF) == 0x2E0C && h.version == 0x01 && h.device_type == 0x02 &&
                           d[apl] == 0x60 && d[apl + 1] == 0x9B && len >= apl + 4 && d[len - 2] == 0x2F &&
                           d[len - 1] == 0x2F;
      if (!sanxing) return Security::DecryptFailed;
      d[apl] = 0x2F;
      d[apl + 1] = 0x2F;
    }
    h.decrypted = true;
    return Security::Decrypted;
  }
  // QUNDIS walk-by block: bytes 5..52 encrypted, ACC = byte 2. The IV uses
  // the identity of the METER: for radio modules (type 0x37) that is the
  // enhanced identification record (ID, M, version, type) in front of the
  // block, not the module's link-layer address (wmbusmeters qheatv2 test
  // "RealKeyHeat": a wrong IV only corrupts the first block).
  size_t b = 0, eid = 0;
  if (!qdsWalkByBlock(d, len, h, b, &eid) || b + 53 > len) return Security::Unknown;
  if (eid && eid + 8 <= len) {
    memcpy(iv, d + eid + 4, 2);      // M
    memcpy(iv + 2, d + eid, 4);      // ID
    iv[6] = d[eid + 6];              // version
    iv[7] = d[eid + 7];              // type
  } else {
    memcpy(iv, d + 2, 2);
    memcpy(iv + 2, d + 4, 6);
  }
  memset(iv + 8, d[b + 2], 8);
  aesCbcDecrypt(key, iv, d + b + 5, 48);
  secureZero(iv, sizeof(iv));
  // Plausibility: the decrypted block must have a known plain layout
  // (medium marker, VIF, BCD readings).
  d[b + 4] = 0x00;  // mark the block as plain text for the walk-by decoder
  QdsWalkBy w;
  if (!decodeQdsWalkBy(d + b, 53, w) || !w.has_total) {
    d[b + 4] = 0x35;
    return Security::DecryptFailed;
  }
  h.decrypted = true;
  return Security::Decrypted;
}


}  // namespace
}  // namespace wmbus
