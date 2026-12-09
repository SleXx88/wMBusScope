#include "costs.h"

#include <Preferences.h>
#include <math.h>
#include <string.h>

#include "../scanner/meters.h"

namespace costs {
namespace {

constexpr const char* kNs = "ms_cost";
constexpr const char* kGlobalKey = "_g";

bool validCurrency(const char* c) {
  if (!c || strlen(c) != 3) return false;
  for (int i = 0; i < 3; ++i)
    if (c[i] < 'A' || c[i] > 'Z') return false;
  return true;
}

void currency(char out[4]) {
  strcpy(out, "EUR");
  Preferences p;
  if (!p.begin(kNs, true)) return;
  char buf[8] = {0};
  if (p.isKey(kGlobalKey)) p.getString(kGlobalKey, buf, sizeof(buf));
  p.end();
  if (validCurrency(buf)) strcpy(out, buf);
}

int daysIn(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return d[m - 1];
}

// "YYYY-MM-DD" (2000..2099) -> true
bool validDate(const char* s) {
  if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
  for (int i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (s[i] < '0' || s[i] > '9') return false;
  const int y = atoi(s), m = atoi(s + 5), d = atoi(s + 8);
  return y >= 2000 && y <= 2099 && m >= 1 && m <= 12 && d >= 1 && d <= daysIn(y, m);
}

// "MM-DD", no 29th of February (the billing year must start every year)
bool validMonthDay(const char* s) {
  if (!s || strlen(s) != 5 || s[2] != '-') return false;
  for (int i : {0, 1, 3, 4})
    if (s[i] < '0' || s[i] > '9') return false;
  const int m = atoi(s), d = atoi(s + 3);
  return m >= 1 && m <= 12 && d >= 1 && d <= daysIn(2001, m);
}

// Free text shown in the UI (escaped there): printable, no control characters.
bool validText(const char* s, size_t max) {
  if (!s) return true;
  const size_t n = strlen(s);
  if (n > max) return false;
  for (size_t i = 0; i < n; ++i)
    if (static_cast<uint8_t>(s[i]) < 0x20) return false;
  return true;
}

bool num(JsonVariantConst v, double lo, double hi, double& out) {
  if (!v.is<double>() && !v.is<long>()) return false;
  const double x = v.as<double>();
  if (!isfinite(x) || x < lo || x > hi) return false;
  out = x;
  return true;
}

}  // namespace

void fill(JsonObject o, const char (*ids)[9], size_t n) {
  char cur[4];
  currency(cur);
  o["currency"] = cur;
  o["max_tariffs"] = kMaxTariffs;
  JsonObject m = o["meters"].to<JsonObject>();
  Preferences p;
  if (!p.begin(kNs, true)) return;  // namespace not created yet: no tariffs
  char buf[kMaxJson + 1];
  for (size_t i = 0; i < n; ++i) {
    if (!p.isKey(ids[i])) continue;
    const size_t len = p.getString(ids[i], buf, sizeof(buf));
    if (!len) continue;
    JsonDocument d;
    if (deserializeJson(d, buf) != DeserializationError::Ok || !d.is<JsonObject>()) continue;
    // const char* (not const char[9]): ArduinoJson copies it instead of keeping
    // a pointer as for a string literal; ids[] lives only until the caller returns.
    m[static_cast<const char*>(ids[i])].set(d.as<JsonObjectConst>());
  }
  p.end();
}

Result applyGlobal(JsonObjectConst in) {
  const char* c = in["currency"] | "";
  if (!validCurrency(c)) return {"invalid_argument", "currency: three capital letters (ISO 4217), e.g. EUR"};
  Preferences p;
  if (!p.begin(kNs, false)) return {"storage_error", "NVS not writable"};
  const bool ok = p.putString(kGlobalKey, c) > 0;
  p.end();
  return ok ? Result{} : Result{"storage_error", "NVS write failed"};
}

Result applyMeter(const char* meter_id, JsonObjectConst in, JsonObject out) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return {"invalid_argument", "meter id"};
  if (in["clear"] | false) {
    forget(id);
    out["meter_id"] = id;
    out["cleared"] = true;
    return {};
  }

  JsonDocument d;
  JsonObject c = d.to<JsonObject>();
  c["enabled"] = in["enabled"] | true;

  JsonArrayConst ta = in["tariffs"];
  if (ta.isNull() || ta.size() == 0) return {"invalid_argument", "tariffs: at least one price period"};
  if (ta.size() > kMaxTariffs) return {"invalid_argument", "tariffs: at most 4 price periods"};
  JsonArray t = c["tariffs"].to<JsonArray>();
  char prev[11] = "";
  bool first = true;
  for (JsonObjectConst x : ta) {
    JsonObject y = t.add<JsonObject>();
    const char* from = x["from"] | "";
    if (*from && !validDate(from)) return {"invalid_argument", "tariffs.from: YYYY-MM-DD or empty"};
    if (!*from && !first) return {"invalid_argument", "tariffs.from: only the first period may be open"};
    if (!first && strcmp(from, prev) <= 0) return {"invalid_argument", "tariffs: periods must be sorted by date"};
    strlcpy(prev, from, sizeof(prev));
    first = false;
    y["from"] = from;
    double v = 0;
    if (!num(x["price"], 0, 1000, v)) return {"invalid_argument", "tariffs.price: 0..1000 per unit"};
    y["price"] = v;
    v = 0;
    if (!x["extra"].isNull() && !num(x["extra"], 0, 1000, v)) return {"invalid_argument", "tariffs.extra: 0..1000 per unit"};
    y["extra"] = v;
    v = 0;
    if (!x["base"].isNull() && !num(x["base"], 0, 10000, v)) return {"invalid_argument", "tariffs.base: 0..10000 per month"};
    y["base"] = v;
  }

  double v = 1;
  if (!in["factor"].isNull() && !num(in["factor"], 0.0001, 1000, v)) return {"invalid_argument", "factor: 0.0001..1000"};
  c["factor"] = v;
  const char* bu = in["billing_unit"] | "";
  if (!validText(bu, 8)) return {"invalid_argument", "billing_unit: at most 8 bytes"};
  c["billing_unit"] = bu;
  v = 0;
  if (!in["advance"].isNull() && !num(in["advance"], 0, 100000, v)) return {"invalid_argument", "advance: 0..100000 per month"};
  c["advance"] = v;
  const char* ps = in["period_start"] | "01-01";
  if (!validMonthDay(ps)) return {"invalid_argument", "period_start: MM-DD (not 02-29)"};
  c["period_start"] = ps;
  if (in["start_reading"].isNull()) {
    c["start_reading"] = nullptr;
  } else {
    if (!num(in["start_reading"], -1e12, 1e12, v)) return {"invalid_argument", "start_reading: number or null"};
    c["start_reading"] = v;
  }
  const char* pv = in["provider"] | "";
  if (!validText(pv, 40)) return {"invalid_argument", "provider: at most 40 bytes"};
  c["provider"] = pv;

  char buf[kMaxJson + 1];
  const size_t len = serializeJson(d, buf, sizeof(buf));
  if (len == 0 || len >= sizeof(buf)) return {"invalid_argument", "settings too long"};
  Preferences p;
  if (!p.begin(kNs, false)) return {"storage_error", "NVS not writable"};
  const bool ok = p.putString(id, buf) == len;
  p.end();
  if (!ok) return {"storage_error", "NVS write failed (full?)"};
  out["meter_id"] = id;
  out["settings"].set(c);
  return {};
}

void forget(const char* meter_id) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return;
  Preferences p;
  if (!p.begin(kNs, false)) return;
  if (p.isKey(id)) p.remove(id);
  p.end();
}

}  // namespace costs
