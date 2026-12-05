#include "wmbus_flags.h"

#include <stdio.h>
#include <string.h>

namespace wmbus {

#include "wmbus_flags_data.inc"

namespace {

void append(char* out, size_t cap, const char* w) {
  if (!w[0]) return;
  const size_t l = strlen(out);
  if (l + 1 >= cap) return;
  snprintf(out + l, cap - l, "%s%s", l ? " " : "", w);
}

bool contains(char* out, const char* w) {
  const size_t n = strlen(w);
  for (const char* p = strstr(out, w); p; p = strstr(p + 1, w))
    if ((p == out || p[-1] == ' ') && (p[n] == 0 || p[n] == ' ')) return true;
  return false;
}

}  // namespace

int flagDriverFor(uint16_t m, uint8_t version, uint8_t type) {
  size_t lo = 0, hi = kFlagMvtCount;
  while (lo < hi) {  // first entry >= (m, type)
    const size_t mid = (lo + hi) / 2;
    const FlagMvt& e = kFlagMvts[mid];
    if (e.m < m || (e.m == m && e.type < type)) lo = mid + 1;
    else hi = mid;
  }
  int any = -1;
  for (size_t i = lo; i < kFlagMvtCount && kFlagMvts[i].m == m && kFlagMvts[i].type == type; ++i) {
    if (!kFlagMvts[i].version_any && kFlagMvts[i].version == version) return kFlagMvts[i].driver;
    if (kFlagMvts[i].version_any && any < 0) any = kFlagMvts[i].driver;
  }
  return any;
}

const FlagDriver* flagDriver(int idx) {
  return idx >= 0 && static_cast<size_t>(idx) < kFlagDriverCount ? &kFlagDrivers[idx] : nullptr;
}

const FlagRule* flagRule(int idx) {
  return idx >= 0 && static_cast<size_t>(idx) < kFlagRuleCount ? &kFlagRules[idx] : nullptr;
}

int flagRuleFor(int drv, const Record& r, const uint8_t* apl) {
  const FlagDriver* d = flagDriver(drv);
  if (!d || (r.flags & kRecSynthetic) || !r.has_value || r.data_len == 0 || r.data_len > 4) return -1;
  const size_t key_len = r.data_offset - r.offset;
  for (uint8_t i = 0; i < d->n_rules; ++i) {
    const FlagRule& f = kFlagRules[d->first_rule + i];
    bool ok = false;
    switch (f.kind) {
      case 0: ok = apl && f.key_len == key_len && !memcmp(apl + r.offset, f.key, key_len); break;
      case 1: ok = r.quantity == Quantity::ErrorFlags; break;
      case 2: ok = r.quantity == Quantity::DigitalInput; break;
      case 3: ok = r.quantity == Quantity::DigitalOutput; break;
    }
    if (ok && f.kind != 0)
      ok = r.function == RecordFunction::Instantaneous && r.storage == f.storage;
    if (ok) return d->first_rule + i;
  }
  return -1;
}

bool flagText(int rule, uint32_t value, char* out, size_t cap, bool* battery) {
  const FlagRule* f = flagRule(rule);
  if (!f || cap == 0) return false;
  out[0] = 0;
  bool batt = false;
  const char* dflt = "OK";
  for (uint8_t l = 0; l < f->n_lookups; ++l) {
    const FlagLookup& lk = kFlagLookups[f->first_lookup + l];
    const uint32_t v = value & lk.mask;
    uint32_t covered = 0;
    bool any = false;
    for (uint16_t k = 0; k < lk.n_maps; ++k) {
      const FlagMap& m = kFlagMaps[lk.first_map + k];
      bool hit;
      if (lk.index) hit = v == m.value;
      else if (m.not_set) hit = (v & m.value) == 0;
      else hit = m.value != 0 && (v & m.value) == m.value;
      if (!lk.index) covered |= m.value;
      if (!hit) continue;
      if (lk.index) covered = lk.mask;
      if (m.name[0] && !contains(out, m.name)) append(out, cap, m.name);
      any = any || m.name[0];
      if (m.battery) batt = true;
    }
    const uint32_t rest = v & ~covered;
    if (rest) {
      char b[24];
      snprintf(b, sizeof(b), "UNKNOWN_0x%lX", static_cast<unsigned long>(rest));
      append(out, cap, b);
    }
    if (!any && !rest && lk.default_text[0]) dflt = lk.default_text;
  }
  if (!out[0]) strlcpy(out, dflt, cap);
  if (battery) *battery = batt;
  return true;
}

}  // namespace wmbus
