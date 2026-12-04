#pragma once
// Wireless M-Bus (EN 13757-4) link layer helpers.
// Pure C++ – no Arduino dependencies – so it can be unit tested on host or target.
//
// Terminology used here:
//   "raw frame"  : the bytes as received on air after sync word / frame type
//                  bytes and after 3-of-6 decoding (T mode), i.e. starting with
//                  the L field and still containing all CRC bytes.
//   "data"       : the link layer bytes with all CRC bytes removed. data[0] is
//                  the original L field as received (not rewritten).

#include <stddef.h>
#include <stdint.h>

namespace wmbus {

enum class FrameFormat : uint8_t { Unknown = 0, A = 1, B = 2 };
enum class CrcStatus : uint8_t { NotChecked = 0, Valid = 1, Invalid = 2 };

const char* toString(FrameFormat f);
const char* toString(CrcStatus c);

// EN 13757-4 CRC: poly 0x3D65, init 0x0000, result complemented.
uint16_t crc16(const uint8_t* data, size_t len);

// Total on-air length (incl. L field and all CRCs) for a given L field.
// Returns 0 if the L field is invalid for that format.
size_t rawLengthFrameA(uint8_t l_field);
size_t rawLengthFrameB(uint8_t l_field);

// Maximum raw frame size (Frame A, L=255) and maximum data size.
constexpr size_t kMaxRawFrame = 290;
constexpr size_t kMaxData = 256;

struct StripResult {
  CrcStatus crc = CrcStatus::NotChecked;
  size_t data_len = 0;       // bytes written to out
  uint8_t blocks = 0;        // number of CRC blocks
  uint8_t bad_blocks = 0;    // number of CRC blocks that failed
  bool first_block_ok = false;
};

// Validate all CRC blocks of a raw frame and copy data bytes (CRC removed) to
// out. raw_len must equal rawLengthFrameX(raw[0]). out must hold kMaxData.
// Returns false on structural errors (length mismatch, bounds); CRC errors are
// reported in result.crc / bad_blocks and still return true.
bool stripFrameA(const uint8_t* raw, size_t raw_len, uint8_t* out, size_t out_cap, StripResult& result);
bool stripFrameB(const uint8_t* raw, size_t raw_len, uint8_t* out, size_t out_cap, StripResult& result);

// ---- 3-of-6 (T mode) ------------------------------------------------------
// Number of encoded bytes needed for n decoded bytes.
constexpr size_t encoded3of6Len(size_t decoded) { return (decoded * 3 + 1) / 2; }
// Decode n_decoded bytes from encoded buffer. Returns false on an invalid
// 6-bit symbol (decoding error) or insufficient input.
bool decode3of6(const uint8_t* enc, size_t enc_len, uint8_t* out, size_t n_decoded);
// Number of invalid 6-bit symbols among the first n_symbols (MSB first).
// Diagnostics only: a real frame with one bit error has exactly one invalid
// symbol, random noise has ~3 of 4 invalid. Returns n_symbols if enc is short.
size_t invalid3of6Symbols(const uint8_t* enc, size_t enc_len, size_t n_symbols);
// Encode (used only by synthetic test vector generation – never transmitted).
size_t encode3of6(const uint8_t* in, size_t n, uint8_t* out, size_t out_cap);

}  // namespace wmbus
