#include "wmbus_header.h"

#include "wmbus_catalog.h"

#include <string.h>

namespace wmbus {

bool decodeManufacturer(uint16_t m, char out[4]) {
  // Bit 15 is ignored like in wmbusmeters ("some meters send the first char
  // in lower case", e.g. Sanxing as KPL with 0xAE0C). Before 1.0.0-beta.2 such
  // codes counted as invalid. The raw M field stays in Header::m_field.
  m &= 0x7FFF;
  const char a = static_cast<char>(((m >> 10) & 0x1F) + 64);
  const char b = static_cast<char>(((m >> 5) & 0x1F) + 64);
  const char c = static_cast<char>((m & 0x1F) + 64);
  out[0] = a; out[1] = b; out[2] = c; out[3] = 0;
  auto ok = [](char x) { return x >= 'A' && x <= 'Z'; };
  if (!(ok(a) && ok(b) && ok(c))) {
    out[0] = 0;
    return false;
  }
  return true;
}

uint16_t encodeManufacturer(const char* s) {
  if (s == nullptr || strlen(s) != 3) return 0;
  uint16_t m = 0;
  for (int i = 0; i < 3; ++i) {
    char c = s[i];
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    if (c < 'A' || c > 'Z') return 0;
    m = static_cast<uint16_t>((m << 5) | (c - 64));
  }
  return m;
}

static void idToString(const uint8_t* id_le, char out[9]) {
  static const char hex[] = "0123456789ABCDEF";
  for (int i = 0; i < 4; ++i) {
    const uint8_t b = id_le[3 - i];
    out[i * 2] = hex[b >> 4];
    out[i * 2 + 1] = hex[b & 0x0F];
  }
  out[8] = 0;
}

static void parseCfg(Header& h, const uint8_t* p) {
  h.has_cfg = true;
  h.cfg = static_cast<uint16_t>(p[0] | (p[1] << 8));
  // OMS / EN 13757-7: bits 12..8 = security mode. For modes 5 and 7 bits 7..4
  // hold the number of encrypted 16-byte blocks. Other modes use different
  // layouts, so N is reported as unknown for them.
  h.security_mode = (h.cfg >> 8) & 0x1F;
  if (h.security_mode == 5 || h.security_mode == 7) {
    h.encrypted_blocks = (h.cfg >> 4) & 0x0F;
  } else if (h.security_mode == 0) {
    h.encrypted_blocks = 0;
  }
}

// Diehl/Sappel PRIOS address field (facts from wmbusmeters
// manufacturer_specificities: detectDiehlFrameInterpretation,
// transformDiehlAddress). Only the PRIOS variants that wMBusScope reads are
// transformed; Diehl OMS frames (CI 0x7A) and alarm frames (CI 0x71) keep the
// standard interpretation, so meters entered with those IDs stay the same.
static void diehlAddress(const uint8_t* d, Header& h) {
  constexpr uint16_t kDME = 0x11A5, kEWT = 0x16F4, kHYD = 0x2324, kSAP = 0x4C30, kSPL = 0x4E0C;
  const uint16_t m = h.m_field & 0x7FFF;
  if (!h.c_field_known || !(m == kDME || m == kEWT || m == kHYD || m == kSAP || m == kSPL)) return;
  const uint8_t ci = h.ci;
  const bool prios = ci >= 0xA0 && ci <= 0xA7;
  const bool scr = ci >= 0xB1 && ci <= 0xB3;
  if (!prios && !scr) return;
  h.diehl_prios = prios;
  if (prios && m == kSAP) {
    // SAP PRIOS: the version byte is part of a 5-byte meter number; the
    // device is a water meter.
    h.version = 0x00;
    h.device_type = 0x07;
  } else {
    // ID in bytes 6..9, version and type in bytes 4 and 5.
    memcpy(h.id_bcd, d + 6, 4);
    idToString(h.id_bcd, h.id);
    h.version = d[4];
    h.device_type = d[5];
  }
  h.ident_version = h.version;
  h.ident_type = h.device_type;
}

bool parseHeader(const uint8_t* d, size_t n, Header& h) {
  h = Header{};
  if (d == nullptr || n < 10) return false;
  h.l_field = d[0];
  h.c_field = d[1];
  h.c_field_known = (h.c_field == 0x44 || h.c_field == 0x46);
  h.m_field = static_cast<uint16_t>(d[2] | (d[3] << 8));
  decodeManufacturer(h.m_field, h.manufacturer);
  memcpy(h.id_bcd, d + 4, 4);
  idToString(h.id_bcd, h.id);
  h.version = d[8];
  h.device_type = d[9];
  h.valid = true;
  h.ident_m = h.m_field & 0x7FFF;
  h.ident_version = h.version;
  h.ident_type = h.device_type;
  if (n < 11) return true;

  size_t pos = 10;
  h.has_ci = true;
  h.ci = d[pos];
  uint8_t ci = h.ci;
  diehlAddress(d, h);

  // Extended link layer
  if (ci >= 0x8C && ci <= 0x8F) {
    h.has_ell = true;
    h.ell_ci = ci;
    size_t ell_len = 0;
    switch (ci) {
      case 0x8C: ell_len = 2; break;                 // CC, ACC
      case 0x8D: ell_len = 2 + 4 + 2; h.ell_encrypted = true; break;  // CC ACC SN PayloadCRC
      case 0x8E: ell_len = 2 + 8; break;             // CC ACC M A
      case 0x8F: ell_len = 2 + 8 + 4 + 2; h.ell_encrypted = true; break;
    }
    if (h.ell_encrypted) {
      // Session number (4 bytes LE) after CC ACC [M A]: bits 31..29 = ENC
      // (0 = no encryption, 1 = AES-128-CTR), EN 13757-4 ELL.
      const size_t sn = pos + 1 + (ci == 0x8D ? 2 : 10);
      if (sn + 4 <= n) {
        const uint32_t v = static_cast<uint32_t>(d[sn]) | (static_cast<uint32_t>(d[sn + 1]) << 8) |
                           (static_cast<uint32_t>(d[sn + 2]) << 16) | (static_cast<uint32_t>(d[sn + 3]) << 24);
        h.ell_enc = static_cast<uint8_t>((v >> 29) & 0x07);
        h.ell_encrypted = h.ell_enc != 0;
        h.ell_sn_offset = static_cast<uint16_t>(sn);
        h.ell_crc_offset = static_cast<uint16_t>(sn + 4);
      }
    }
    pos += 1 + ell_len;
    if (h.ell_encrypted) {  // payload CRC and payload are encrypted (AES-CTR): stop here
      h.tpl = TplType::Unknown;
      return true;
    }
    if (pos >= n) return true;
  }
  parseAfterEll(d, n, h, pos);
  return true;
}

namespace {

// AFL fields after CI and AFL.L, in this order (EN 13757-7 clause 6):
// FCL(2), MCL(1) if FCL bit 13, KI(2) if bit 9, MCR(4) if bit 11, MAC if bit
// 10 (length from MCL bits 3..0), ML(2) if bit 12. Fields outside AFL.L are
// not recorded.
void parseAfl(const uint8_t* d, size_t n, Header& h, size_t pos) {
  const size_t end = pos + 2 + d[pos + 1];
  if (end > n || end > 0x100) return;  // offsets are stored in one byte
  size_t p = pos + 2;
  if (p + 2 > end) return;
  const uint16_t fc = static_cast<uint16_t>(d[p] | (d[p + 1] << 8));
  p += 2;
  if (fc & 0x2000) {
    if (p + 1 > end) return;
    h.afl_mcl = d[p];
    p += 1;
  }
  if (fc & 0x0200) p += 2;  // key information
  if (fc & 0x0800) {
    if (p + 4 > end) return;
    h.afl_counter_offset = static_cast<uint8_t>(p);
    p += 4;
  }
  if (fc & 0x0400) {
    static const uint8_t kMacLen[16] = {0, 0, 0, 2, 4, 8, 12, 16, 12, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ml = kMacLen[h.afl_mcl & 0x0F];
    if (ml == 0 || p + ml > end) return;
    h.afl_mac_offset = static_cast<uint8_t>(p);
    h.afl_mac_len = ml;
    p += ml;
  }
  if (fc & 0x1000) {
    if (p + 2 > end) return;
    h.afl_ml_offset = static_cast<uint8_t>(p);
  }
}

}  // namespace

size_t aplOffset(const Header& h) {
  if (!h.has_tpl_ci) return 0;
  const size_t pos = h.tpl_offset;
  switch (h.tpl) {
    case TplType::None:
    case TplType::Mfct: return pos + 1;
    case TplType::Short: return pos + 5 + (h.has_cfg_ext ? 1 : 0);
    case TplType::Long: return pos + 13 + (h.has_cfg_ext ? 1 : 0);
    default: return 0;
  }
}

void parseAfterEll(const uint8_t* d, size_t n, Header& h, size_t pos) {
  if (pos >= n) return;
  uint8_t ci = d[pos];
  // Authentication and fragmentation layer (EN 13757-7): CI 0x90, AFL.L,
  // AFL.L bytes (FCL, MCL, KI, MCR, MAC, ML). The fields are located for
  // security mode 7 (wmbus_crypto); the TPL behind it carries the mode.
  if (ci == 0x90) {
    if (pos + 1 >= n) return;
    h.has_afl = true;
    if (pos <= 0xFF) {
      h.afl_offset = static_cast<uint8_t>(pos);
      parseAfl(d, n, h, pos);
    }
    pos += 2 + d[pos + 1];
    if (pos >= n) return;
    ci = d[pos];
  }
  h.has_tpl_ci = true;
  h.tpl_offset = static_cast<uint16_t>(pos);
  h.tpl_ci = ci;

  switch (ci) {
    case 0x78:  // no TPL header
      h.tpl = TplType::None;
      h.security_mode = 0;
      h.encrypted_blocks = 0;
      break;
    case 0x7A:  // short TPL header: ACC STS CFG(2)
      h.tpl = TplType::Short;
      if (pos + 5 <= n) {
        h.access_no = d[pos + 1];
        h.status = d[pos + 2];
        parseCfg(h, d + pos + 3);
        if (h.security_mode == 7 && pos + 6 <= n) {
          h.has_cfg_ext = true;
          h.cfg_ext = d[pos + 5];
        }
      }
      break;
    case 0x72:  // long TPL header: ID(4) M(2) VER TYPE ACC STS CFG(2)
      h.tpl = TplType::Long;
      if (pos + 13 <= n) {
        h.has_tpl_addr = true;
        h.tpl_m_field = static_cast<uint16_t>(d[pos + 5] | (d[pos + 6] << 8));
        h.tpl_version = d[pos + 7];
        h.tpl_type = d[pos + 8];
        h.access_no = d[pos + 9];
        h.status = d[pos + 10];
        parseCfg(h, d + pos + 11);
        if (h.security_mode == 7 && pos + 14 <= n) {
          h.has_cfg_ext = true;
          h.cfg_ext = d[pos + 13];
        }
      }
      break;
    default:
      // Manufacturer specific application layer (EN 13757-7 table 2):
      // proprietary layout, not necessarily encrypted.
      if (ci >= 0xA0 && ci <= 0xB7) h.tpl = TplType::Mfct;
      else h.tpl = TplType::Unknown;  // further CI values deliberately not interpreted
      break;
  }
  resolveIdentity(h);
}

const char* deviceTypeName(uint8_t t) {
  switch (t) {
    case 0x00: return "other";
    case 0x01: return "oil";
    case 0x02: return "electricity";
    case 0x03: return "gas";
    case 0x04: return "heat";
    case 0x05: return "steam";
    case 0x06: return "warm_water";
    case 0x07: return "water";
    case 0x08: return "heat_cost_allocator";
    case 0x09: return "compressed_air";
    case 0x0A: return "cooling_outlet";
    case 0x0B: return "cooling_inlet";
    case 0x0C: return "heat_inlet";
    case 0x0D: return "heat_cooling";
    case 0x0E: return "bus_system_component";
    case 0x15: return "hot_water";
    case 0x16: return "cold_water";
    case 0x17: return "dual_water";
    case 0x18: return "pressure";
    case 0x19: return "ad_converter";
    case 0x1A: return "smoke_detector";
    case 0x1B: return "room_sensor";
    case 0x1C: return "gas_detector";
    case 0x20: return "breaker";
    case 0x21: return "valve";
    case 0x25: return "display";
    case 0x28: return "waste_water";
    case 0x29: return "garbage";
    // EN 13757-7 / OMS: 0x31 communication controller, 0x32/0x33 repeater,
    // 0x36 radio converter (system side), 0x37 radio converter (meter side).
    // Before 0.9.0 0x31/0x37 were mislabelled.
    case 0x31: return "communication_controller";
    case 0x32: return "unidirectional_repeater";
    case 0x33: return "bidirectional_repeater";
    case 0x36: return "radio_converter_system_side";
    case 0x37: return "radio_converter_meter_side";
    default: return "unknown";
  }
}

}  // namespace wmbus
