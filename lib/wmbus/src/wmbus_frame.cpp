#include "wmbus_frame.h"

#include <string.h>

namespace wmbus {

const char* toString(FrameFormat f) {
  switch (f) {
    case FrameFormat::A: return "A";
    case FrameFormat::B: return "B";
    default: return "unknown";
  }
}

const char* toString(CrcStatus c) {
  switch (c) {
    case CrcStatus::Valid: return "valid";
    case CrcStatus::Invalid: return "invalid";
    default: return "not_checked";
  }
}

uint16_t crc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0x0000;
  for (size_t i = 0; i < len; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x3D65) : static_cast<uint16_t>(crc << 1);
    }
  }
  return static_cast<uint16_t>(~crc);
}

static bool crcOk(const uint8_t* block, size_t len) {
  const uint16_t c = crc16(block, len);
  return block[len] == static_cast<uint8_t>(c >> 8) && block[len + 1] == static_cast<uint8_t>(c & 0xFF);
}

// Frame A: block 1 = L C M M A A A A A A (10 bytes) + CRC,
// following blocks 16 data bytes + CRC, last block (L-9) mod 16 data bytes + CRC.
// L counts all bytes after L excluding CRCs.
size_t rawLengthFrameA(uint8_t l) {
  if (l < 9) return 0;
  const size_t rest = static_cast<size_t>(l) - 9;
  const size_t blocks = (rest + 15) / 16;
  return 10 + 2 + rest + 2 * blocks;
}

// Frame B: L counts all bytes after L including CRCs.
// Block 1 (10 bytes) + block 2 (max 118 bytes incl. CRC) share one CRC;
// optional block 3 carries its own CRC.
size_t rawLengthFrameB(uint8_t l) {
  if (l < 11) return 0;
  if (l == 128 || l == 129) return 0;  // block 3 would hold no data bytes
  return static_cast<size_t>(l) + 1;
}

bool stripFrameA(const uint8_t* raw, size_t raw_len, uint8_t* out, size_t out_cap, StripResult& r) {
  r = StripResult{};
  if (raw == nullptr || out == nullptr || raw_len < 12) return false;
  const size_t expect = rawLengthFrameA(raw[0]);
  if (expect == 0 || expect != raw_len || out_cap < static_cast<size_t>(raw[0]) + 1) return false;

  size_t in = 0, o = 0;
  // block 1
  r.blocks++;
  r.first_block_ok = crcOk(raw, 10);
  if (!r.first_block_ok) r.bad_blocks++;
  memcpy(out, raw, 10);
  o = 10;
  in = 12;
  while (in < raw_len) {
    const size_t remaining_data = raw_len - in - 2;
    const size_t n = remaining_data > 16 ? 16 : remaining_data;
    if (n == 0 || in + n + 2 > raw_len) return false;
    r.blocks++;
    if (!crcOk(raw + in, n)) r.bad_blocks++;
    memcpy(out + o, raw + in, n);
    o += n;
    in += n + 2;
  }
  r.data_len = o;
  r.crc = r.bad_blocks ? CrcStatus::Invalid : CrcStatus::Valid;
  return o == static_cast<size_t>(raw[0]) + 1;
}

bool stripFrameB(const uint8_t* raw, size_t raw_len, uint8_t* out, size_t out_cap, StripResult& r) {
  r = StripResult{};
  if (raw == nullptr || out == nullptr) return false;
  if (raw_len < 12) return false;
  const size_t expect = rawLengthFrameB(raw[0]);
  if (expect == 0 || expect != raw_len) return false;

  if (raw_len <= 128) {
    const size_t n = raw_len - 2;  // block1 + block2 data
    if (out_cap < n) return false;
    r.blocks = 1;
    r.first_block_ok = crcOk(raw, n);
    if (!r.first_block_ok) r.bad_blocks = 1;
    memcpy(out, raw, n);
    r.data_len = n;
  } else {
    const size_t n1 = 126;                 // bytes 0..125, CRC at 126..127
    const size_t n3 = raw_len - 128 - 2;   // block 3 data
    if (out_cap < n1 + n3) return false;
    r.blocks = 2;
    r.first_block_ok = crcOk(raw, n1);
    if (!r.first_block_ok) r.bad_blocks++;
    if (!crcOk(raw + 128, n3)) r.bad_blocks++;
    memcpy(out, raw, n1);
    memcpy(out + n1, raw + 128, n3);
    r.data_len = n1 + n3;
  }
  r.crc = r.bad_blocks ? CrcStatus::Invalid : CrcStatus::Valid;
  return true;
}

// ---- 3-of-6 ---------------------------------------------------------------
// EN 13757-4 table: nibble -> 6 bit code word (each with exactly three '1').
static const uint8_t kEnc3of6[16] = {0x16, 0x0D, 0x0E, 0x0B, 0x1C, 0x19, 0x1A, 0x13,
                                     0x2C, 0x25, 0x26, 0x23, 0x34, 0x31, 0x32, 0x29};

static int decodeSymbol(uint8_t code) {
  for (int i = 0; i < 16; ++i)
    if (kEnc3of6[i] == code) return i;
  return -1;
}

size_t invalid3of6Symbols(const uint8_t* enc, size_t enc_len, size_t n_symbols) {
  if (enc == nullptr || enc_len * 8 < n_symbols * 6) return n_symbols;
  size_t bad = 0, bitpos = 0;
  for (size_t i = 0; i < n_symbols; ++i) {
    uint8_t sym = 0;
    for (int b = 0; b < 6; ++b, ++bitpos)
      sym = static_cast<uint8_t>((sym << 1) | ((enc[bitpos >> 3] >> (7 - (bitpos & 7))) & 1));
    if (decodeSymbol(sym) < 0) ++bad;
  }
  return bad;
}

bool decode3of6(const uint8_t* enc, size_t enc_len, uint8_t* out, size_t n_decoded) {
  if (enc == nullptr || out == nullptr) return false;
  if (enc_len < encoded3of6Len(n_decoded)) return false;
  // Read 6-bit symbols MSB first from the bit stream.
  size_t bitpos = 0;
  for (size_t i = 0; i < n_decoded; ++i) {
    uint8_t nib[2];
    for (int k = 0; k < 2; ++k) {
      uint8_t sym = 0;
      for (int b = 0; b < 6; ++b, ++bitpos) {
        const uint8_t bit = (enc[bitpos >> 3] >> (7 - (bitpos & 7))) & 1;
        sym = static_cast<uint8_t>((sym << 1) | bit);
      }
      const int v = decodeSymbol(sym);
      if (v < 0) return false;
      nib[k] = static_cast<uint8_t>(v);
    }
    out[i] = static_cast<uint8_t>((nib[0] << 4) | nib[1]);
  }
  return true;
}

size_t encode3of6(const uint8_t* in, size_t n, uint8_t* out, size_t out_cap) {
  const size_t need = encoded3of6Len(n);
  if (out_cap < need) return 0;
  memset(out, 0, need);
  size_t bitpos = 0;
  for (size_t i = 0; i < n; ++i) {
    const uint8_t syms[2] = {kEnc3of6[in[i] >> 4], kEnc3of6[in[i] & 0x0F]};
    for (uint8_t sym : syms) {
      for (int b = 5; b >= 0; --b, ++bitpos) {
        if ((sym >> b) & 1) out[bitpos >> 3] |= static_cast<uint8_t>(0x80 >> (bitpos & 7));
      }
    }
  }
  return need;
}

}  // namespace wmbus
