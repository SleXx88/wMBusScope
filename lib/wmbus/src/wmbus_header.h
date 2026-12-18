#pragma once
// Link layer / transport layer header interpretation (EN 13757-4/-7, OMS).
// Operates on CRC-stripped data (see wmbus_frame.h). All accesses are bounds
// checked; unknown values are reported as unknown instead of being guessed.

#include <stddef.h>
#include <stdint.h>

namespace wmbus {

// Mfct: manufacturer specific CI (0xA0..0xB7), payload follows the CI byte.
enum class TplType : uint8_t { Unknown = 0, None = 1, Short = 2, Long = 3, Mfct = 4 };

struct Header {
  bool valid = false;          // DLL header (L..type) present
  uint8_t l_field = 0;
  uint8_t c_field = 0;
  bool c_field_known = false;  // 0x44 SND_NR or 0x46 SND_IR (per wmbusmeters)
  uint16_t m_field = 0;        // manufacturer code (little endian on air)
  char manufacturer[4] = {0};  // 3 letters, "" if invalid
  uint8_t id_bcd[4] = {0};     // as on air (LSB first)
  char id[9] = {0};            // 8 hex/BCD digits, MSB first, leading zeros kept
  uint8_t version = 0;
  uint8_t device_type = 0;     // medium
  bool has_ci = false;
  uint8_t ci = 0;              // CI field of the outermost layer
  bool has_ell = false;        // extended link layer (CI 0x8C..0x8F)
  uint8_t ell_ci = 0;
  bool has_tpl_ci = false;     // CI after ELL (or == ci if no ELL)
  uint8_t tpl_ci = 0;
  TplType tpl = TplType::Unknown;
  bool has_cfg = false;        // configuration field available
  uint16_t cfg = 0;            // configuration field (little endian on air)
  int security_mode = -1;      // -1 unknown; 0 = none; 5 = AES-CBC IV; 7 ...
  int encrypted_blocks = -1;   // N field from configuration (mode 5/7), -1 unknown
  uint8_t access_no = 0;
  uint8_t status = 0;
  bool ell_encrypted = false;  // ELL with session number (0x8D/0x8F), ENC != 0
  uint8_t ell_enc = 0;         // ENC bits of the session number (1 = AES-128-CTR)
  uint16_t ell_sn_offset = 0;  // offset of the session number (valid if ell_encrypted)
  uint16_t ell_crc_offset = 0; // offset of the payload CRC, start of the encrypted part
  bool has_afl = false;        // authentication and fragmentation layer (CI 0x90)
  // AFL fields (EN 13757-7 clause 6), offsets into the telegram (at most
  // 256 bytes, so one byte each; kept small, the header is part of every
  // stored telegram), 0 = absent. Needed for security mode 7: the message
  // counter enters the key derivation, the MAC proves the key.
  uint8_t afl_offset = 0;           // CI 0x90
  uint8_t afl_mcl = 0;              // message control (bits 3..0: MAC type)
  uint8_t afl_counter_offset = 0;   // AFL.MCR, 4 bytes, LSB first
  uint8_t afl_mac_offset = 0;       // AFL.MAC
  uint8_t afl_mac_len = 0;
  uint8_t afl_ml_offset = 0;        // AFL.ML, 2 bytes
  // Mode 7 (OMS security profile B): one configuration extension byte
  // follows the CFG field; bits 5..4 select the key derivation (1 = AES-CMAC).
  bool has_cfg_ext = false;
  uint8_t cfg_ext = 0;
  uint16_t tpl_offset = 0;     // offset of the TPL CI byte (valid if has_tpl_ci)
  bool decrypted = false;      // payload was decrypted in place (wmbus_crypto)
  // Address of the long TPL header (CI 0x72). Radio converters (type 0x37)
  // and some gas modules carry the meter behind it.
  bool has_tpl_addr = false;
  uint16_t tpl_m_field = 0;
  uint8_t tpl_version = 0;
  uint8_t tpl_type = 0;
  // Triple used to identify the device in the catalog: the link layer one,
  // or the long TPL one if only that is known (wmbusmeters pickMeterDriver).
  // Address, whitelist and decryption always use the link layer fields.
  uint16_t ident_m = 0;
  uint8_t ident_version = 0;
  uint8_t ident_type = 0;
  bool ident_inner = false;    // identity taken from the long TPL header
  // Diehl/Sappel IZAR "PRIOS" (1.0.0-beta.7, D61): manufacturers DME, EWT, HYD,
  // SAP, SPL with CI 0xA0..0xA7 (PRIOS) or 0xB1..0xB3 (PRIOS_SCR). The address
  // field is coded differently: parseHeader() reports the meter address as the
  // meter and wmbusmeters show it (id from bytes 6..9, version/type from 4/5;
  // SAP PRIOS: id as on air, version 0, water). The payload of CI 0xA0..0xA7 is
  // scrambled with publicly known default keys; wMBusScope descrambles it only
  // for own meters (wmbus_crypto descramblePrios), never for other devices.
  bool diehl_prios = false;    // CI 0xA0..0xA7: scrambled PRIOS payload
  bool prios_plain = false;    // payload descrambled in place
};

// Decode the 2-byte manufacturer code into three letters. Returns false if
// any letter is outside A..Z.
bool decodeManufacturer(uint16_t m, char out[4]);
// Encode three letters (A..Z) into manufacturer code. Returns 0 on error.
uint16_t encodeManufacturer(const char* three);

// Parse header from CRC-stripped data. data_len must be >= 10.
bool parseHeader(const uint8_t* data, size_t data_len, Header& h);

// Offset of the first application data byte behind the TPL header (CI,
// short/long header, configuration extension), 0 if not known.
size_t aplOffset(const Header& h);

// Continue parsing (AFL, TPL) at `pos`, after the payload of an encrypted
// ELL has been decrypted in place (wmbus_crypto). Keeps the DLL/ELL fields.
void parseAfterEll(const uint8_t* data, size_t data_len, Header& h, size_t pos);

const char* deviceTypeName(uint8_t t);

}  // namespace wmbus
