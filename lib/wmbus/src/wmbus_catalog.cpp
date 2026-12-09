#include "wmbus_catalog.h"

#include "wmbus_header.h"

namespace wmbus {

namespace {
#include "wmbus_catalog_data.inc"

constexpr uint16_t kTCH = 0x5068;  // Techem
}  // namespace

const char* toString(DeviceClass c) {
  static const char* const k[] = {
      "unknown",      "water",           "cold_water",       "warm_water",       "hot_water",
      "heat",         "cooling",         "heat_cooling",     "heat_cost_allocator", "electricity",
      "gas",          "oil",             "steam",            "compressed_air",   "pressure",
      "smoke_detector", "gas_detector",  "room_sensor",      "door_window",      "pulse_counter",
      "voltage_sensor", "ad_converter",  "breaker",          "valve",            "display",
      "repeater",     "radio_converter", "comm_controller",  "system_component", "waste_water",
      "garbage",      "other"};
  static_assert(sizeof(k) / sizeof(k[0]) == static_cast<size_t>(DeviceClass::Count), "class names");
  const size_t i = static_cast<size_t>(c);
  return i < sizeof(k) / sizeof(k[0]) ? k[i] : "unknown";
}

const char* toString(Driver d) {
  switch (d) {
    case Driver::None: return "none";
    case Driver::Oms: return "oms";
    case Driver::QdsWalkBy: return "qds_walkby";
    case Driver::TechemMkRadio3: return "techem_mkradio3";
    case Driver::TechemMkRadio4: return "techem_mkradio4";
    case Driver::TechemFhkv3: return "techem_fhkv3";
    case Driver::EiSmoke: return "ei_smoke";
    case Driver::DiehlIzar: return "diehl_izar";
    default: return "none";
  }
}

const char* driverDescription(Driver d) {
  switch (d) {
    case Driver::None: return "kein Decoder";
    case Driver::Oms: return "OMS/EN 13757-3 generisch";
    case Driver::QdsWalkBy: return "QUNDIS Q-Kurztelegramm (0D FF 5F)";
    case Driver::TechemMkRadio3: return "Techem MK Radio 3 (CI A2)";
    case Driver::TechemMkRadio4: return "Techem MK Radio 4 (CI A2)";
    case Driver::TechemFhkv3: return "Techem FHKV data III (CI A0/A2)";
    case Driver::EiSmoke: return "Ei Electronics Rauchwarnmelder (OMS-Felder)";
    case Driver::DiehlIzar: return "Diehl IZAR PRIOS (nur eigene Zähler)";
    default: return "";
  }
}

const char* toString(Certainty c) {
  switch (c) {
    case Certainty::Identified: return "identified";
    case Certainty::Suspected: return "suspected";
    default: return "none";
  }
}

const char* manufacturerName(uint16_t m) {
  m &= 0x7FFF;  // bit 15 ignored, see decodeManufacturer
  size_t lo = 0, hi = kMfrCount;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (kMfrCode[mid] < m) lo = mid + 1;
    else hi = mid;
  }
  return (lo < kMfrCount && kMfrCode[lo] == m) ? kMfrName[lo] : nullptr;
}
size_t manufacturerCount() { return kMfrCount; }
void manufacturerAt(size_t i, uint16_t& m, const char*& name) {
  m = i < kMfrCount ? kMfrCode[i] : 0;
  name = i < kMfrCount ? kMfrName[i] : "";
}
size_t familyCount() { return kFamilyCount; }
const FamilyRow& familyAt(size_t i) { return kFamilies[i < kFamilyCount ? i : 0]; }
size_t modelCount() { return kModelCount; }
const ModelRow& modelAt(size_t i) { return kModels[i < kModelCount ? i : 0]; }

DeviceClass classFromMedium(uint16_t m, uint8_t t) {
  if (m == kTCH) {
    switch (t) {
      case 0x62: return DeviceClass::WarmWater;
      case 0x72: return DeviceClass::ColdWater;
      case 0x80: return DeviceClass::HeatCostAllocator;
      case 0x43: case 0xC3: return DeviceClass::Heat;
      case 0xF0: return DeviceClass::SmokeDetector;
      default: break;
    }
  }
  switch (t) {
    case 0x00: return DeviceClass::Other;
    case 0x01: return DeviceClass::Oil;
    case 0x02: return DeviceClass::Electricity;
    case 0x03: return DeviceClass::Gas;
    case 0x04: case 0x0C: return DeviceClass::Heat;
    case 0x05: return DeviceClass::Steam;
    case 0x06: return DeviceClass::WarmWater;
    case 0x07: case 0x17: return DeviceClass::Water;
    case 0x08: return DeviceClass::HeatCostAllocator;
    case 0x09: return DeviceClass::CompressedAir;
    case 0x0A: case 0x0B: return DeviceClass::Cooling;
    case 0x0D: return DeviceClass::HeatCooling;
    case 0x0E: return DeviceClass::SystemComponent;
    case 0x15: return DeviceClass::HotWater;
    case 0x16: return DeviceClass::ColdWater;
    case 0x18: return DeviceClass::Pressure;
    case 0x19: return DeviceClass::AdConverter;
    case 0x1A: return DeviceClass::SmokeDetector;
    case 0x1B: return DeviceClass::RoomSensor;
    case 0x1C: return DeviceClass::GasDetector;
    case 0x20: return DeviceClass::Breaker;
    case 0x21: return DeviceClass::Valve;
    case 0x25: return DeviceClass::Display;
    case 0x28: return DeviceClass::WasteWater;
    case 0x29: return DeviceClass::Garbage;
    case 0x31: return DeviceClass::CommController;
    case 0x32: case 0x33: return DeviceClass::Repeater;
    case 0x36: case 0x37: return DeviceClass::RadioConverter;
    default: return DeviceClass::Unknown;
  }
}

void resolveIdentity(Header& h) {
  h.ident_m = h.m_field & 0x7FFF;  // bit 15 ignored, see decodeManufacturer
  h.ident_version = h.version;
  h.ident_type = h.device_type;
  h.ident_inner = false;
  if (!h.has_tpl_addr) return;
  const uint16_t tm = h.tpl_m_field & 0x7FFF;
  if (tm == h.ident_m && h.tpl_version == h.version && h.tpl_type == h.device_type) return;
  if (identify(h.ident_m, h.version, h.device_type).family >= 0) return;  // link layer wins
  if (identify(tm, h.tpl_version, h.tpl_type).family < 0) return;
  h.ident_m = tm;
  h.ident_version = h.tpl_version;
  h.ident_type = h.tpl_type;
  h.ident_inner = true;
}

const char* mediumName(uint16_t m, uint8_t t) {
  if (m == kTCH) {
    switch (t) {
      case 0x62: return "warm_water";
      case 0x72: return "cold_water";
      case 0x80: return "heat_cost_allocator";
      case 0x43: case 0xC3: return "heat";
      case 0xF0: return "smoke_detector";
      default: break;
    }
  }
  return deviceTypeName(t);
}

Identification identify(uint16_t m, uint8_t version, uint8_t type, Driver hint) {
  m &= 0x7FFF;  // bit 15 ignored like in wmbusmeters driver detection
  Identification r;
  r.manufacturer_name = manufacturerName(m);
  // Rows are sorted by (m, version, type); find the first row of this
  // manufacturer and scan its (small) block.
  size_t lo = 0, hi = kModelCount;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (kModels[mid].m < m) lo = mid + 1;
    else hi = mid;
  }
  int16_t exact = -1, wild = -1;
  uint8_t n_exact = 0, n_wild = 0, last_exact = 0xFF, last_wild = 0xFF;
  for (size_t i = lo; i < kModelCount && kModels[i].m == m; ++i) {
    const ModelRow& row = kModels[i];
    if (row.type != type) continue;
    if (!row.version_any && row.version == version) {
      if (exact < 0) exact = row.family;
      if (row.family != last_exact) { n_exact++; last_exact = row.family; }
    } else if (row.version_any) {
      if (wild < 0) wild = row.family;
      if (row.family != last_wild) { n_wild++; last_wild = row.family; }
    }
  }
  const DeviceClass medium = classFromMedium(m, type);
  if (exact >= 0) {
    r.family = exact;
    r.certainty = Certainty::Identified;
    r.candidates = n_exact;
  } else if (wild >= 0) {
    r.family = wild;
    r.certainty = Certainty::Suspected;
    r.candidates = n_wild;
  }
  if (r.family >= 0) {
    const FamilyRow& f = kFamilies[r.family];
    r.cls = static_cast<DeviceClass>(f.cls);
    // The medium byte is more specific for water (cold/warm/hot) and heat.
    const bool water_sub = medium == DeviceClass::ColdWater || medium == DeviceClass::WarmWater ||
                           medium == DeviceClass::HotWater;
    if ((r.cls == DeviceClass::Water && water_sub) ||
        (r.cls == DeviceClass::Heat && (medium == DeviceClass::HeatCooling || medium == DeviceClass::Cooling))) {
      r.cls = medium;
      r.class_from_medium = true;
    }
    if (r.cls == DeviceClass::Unknown) {
      r.cls = medium;
      r.class_from_medium = true;
    }
    r.driver = static_cast<Driver>(f.driver);
    if (r.driver == Driver::None) r.driver = hint;
  } else {
    r.cls = medium;
    r.class_from_medium = true;
    r.driver = hint;
  }
  const bool class_known = r.cls != DeviceClass::Unknown && r.cls != DeviceClass::Other;
  if (r.certainty == Certainty::Identified) {
    r.level = kFamilies[r.family].level;
    // A family without own decoder is still decodable if the telegram turns
    // out to be standard OMS: that is level 4 at most (not reference tested).
    if (r.level == 3 && hint == Driver::Oms) r.level = 4;
  } else if (class_known) {
    r.level = 2;
  } else if (r.manufacturer_name) {
    r.level = 1;
  }
  return r;
}

}  // namespace wmbus
