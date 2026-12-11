#include "costs.h"

#include <Preferences.h>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include "../network/net_manager.h"
#include "../scanner/meters.h"
#include "../storage/sd_log.h"

namespace costs {
namespace {

constexpr const char* kNs = "ms_cost";
constexpr const char* kGlobalKey = "_g";

// Tariff JSON buffer on the heap, not on the stack: /costs runs in the web
// server task (async_tcp), and two of these 701-byte buffers on its stack
// overflowed it (crash 2026-12-11, docs/dev/TEST_REPORT.md).
struct JsonBuf {
  char* p = static_cast<char*>(malloc(kMaxJson + 1));
  JsonBuf() { if (p) p[0] = 0; }
  ~JsonBuf() { free(p); }
  JsonBuf(const JsonBuf&) = delete;
  JsonBuf& operator=(const JsonBuf&) = delete;
};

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


volatile uint32_t g_gen = 1;

using calc::Period;
using calc::Tariff;
using calc::at;

int32_t parseDay(const char* s) {  // "YYYY-MM-DD" (validated) -> day number
  return dayNumber(atoi(s), atoi(s + 5), atoi(s + 8));
}

bool loadTariff(const char* id, Tariff& t, char cur[4]) {
  currency(cur);
  Preferences p;
  if (!p.begin(kNs, true)) return false;
  JsonBuf buf;
  const size_t len = buf.p && p.isKey(id) ? p.getString(id, buf.p, kMaxJson + 1) : 0;
  p.end();
  if (!len) return false;
  JsonDocument d;
  if (deserializeJson(d, buf.p) != DeserializationError::Ok) return false;
  t.enabled = d["enabled"] | true;
  for (JsonObjectConst x : d["tariffs"].as<JsonArrayConst>()) {
    if (t.n == kMaxTariffs) break;
    const char* from = x["from"] | "";
    Period& q = t.p[t.n++];
    q.from = *from ? parseDay(from) : INT32_MIN;
    q.price = x["price"] | 0.0;
    q.extra = x["extra"] | 0.0;
    q.base = x["base"] | 0.0;
  }
  t.factor = d["factor"] | 1.0;
  if (!(t.factor > 0)) t.factor = 1;
  t.advance = d["advance"] | 0.0;
  t.start_reading = d["start_reading"].isNull() ? NAN : d["start_reading"].as<double>();
  const char* ps = d["period_start"] | "01-01";
  if (validMonthDay(ps)) {
    t.ps_month = static_cast<uint8_t>(atoi(ps));
    t.ps_day = static_cast<uint8_t>(atoi(ps + 3));
  }
  return t.enabled && t.n > 0;
}

// storage::DayRow -> calc::Day, called under the log lock
void onDay(const storage::DayRow& r, void* vp) {
  calc::add(*static_cast<calc::Walk*>(vp), calc::Day{r.date, r.first, r.last, r.has_value});
}

double round2(double v) { return isfinite(v) ? round(v * 100.0) / 100.0 : v; }
void putMoney(JsonObject o, const char* k, double v) {
  if (isfinite(v)) o[k] = round2(v);
  else o[k] = nullptr;
}
void putNum(JsonObject o, const char* k, double v, int dec) {
  if (!isfinite(v)) {
    o[k] = nullptr;
    return;
  }
  const double f = pow(10.0, dec);
  o[k] = round(v * f) / f;
}

}  // namespace

void fill(JsonObject o, const char (*ids)[9], const char (*keys)[9], const double* readings, size_t n) {
  char cur[4];
  currency(cur);
  o["currency"] = cur;
  o["max_tariffs"] = kMaxTariffs;
  JsonObject m = o["meters"].to<JsonObject>();
  Preferences p;
  if (!p.begin(kNs, true)) return;  // namespace not created yet: no tariffs
  JsonBuf buf;
  for (size_t i = 0; buf.p && i < n; ++i) {
    if (!p.isKey(keys[i])) continue;
    const size_t len = p.getString(keys[i], buf.p, kMaxJson + 1);
    if (!len) continue;
    JsonDocument d;
    if (deserializeJson(d, buf.p) != DeserializationError::Ok || !d.is<JsonObject>()) continue;
    // const char* (not const char[9]): ArduinoJson copies it instead of keeping
    // a pointer as for a string literal; ids[] lives only until the caller returns.
    m[static_cast<const char*>(ids[i])].set(d.as<JsonObjectConst>());
  }
  p.end();
  // summaries after closing the namespace (summarize opens it again)
  Summary* sum = new (std::nothrow) Summary();
  if (!sum) return;
  for (size_t i = 0; i < n; ++i) {
    JsonObject x = m[static_cast<const char*>(ids[i])].as<JsonObject>();
    if (x.isNull()) continue;
    if (summarize(keys[i], readings ? readings[i] : NAN, *sum)) fillSummary(x["summary"].to<JsonObject>(), *sum);
  }
  delete sum;
}

Result applyGlobal(JsonObjectConst in) {
  const char* c = in["currency"] | "";
  if (!validCurrency(c)) return {"invalid_argument", "currency: three capital letters (ISO 4217), e.g. EUR"};
  Preferences p;
  if (!p.begin(kNs, false)) return {"storage_error", "NVS not writable"};
  const bool ok = p.putString(kGlobalKey, c) > 0;
  p.end();
  g_gen = g_gen + 1;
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

  JsonBuf buf;
  if (!buf.p) return {"low_memory", "not enough memory, retry"};
  const size_t len = serializeJson(d, buf.p, kMaxJson + 1);
  if (len == 0 || len >= kMaxJson + 1) return {"invalid_argument", "settings too long"};
  Preferences p;
  if (!p.begin(kNs, false)) return {"storage_error", "NVS not writable"};
  const bool ok = p.putString(id, buf.p) == len;
  p.end();
  if (!ok) return {"storage_error", "NVS write failed (full?)"};
  g_gen = g_gen + 1;
  out["meter_id"] = id;
  out["settings"].set(c);
  return {};
}

bool exportMeter(const char* meter_id, JsonObject out) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return false;
  Preferences p;
  if (!p.begin(kNs, true)) return false;
  JsonBuf buf;
  const size_t len = buf.p && p.isKey(id) ? p.getString(id, buf.p, kMaxJson + 1) : 0;
  p.end();
  JsonDocument d;
  if (!len || deserializeJson(d, buf.p) != DeserializationError::Ok || !d.is<JsonObject>()) return false;
  out.set(d.as<JsonObjectConst>());
  return true;
}

void exportCurrency(char out[4]) { currency(out); }

void forget(const char* meter_id) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return;
  Preferences p;
  if (!p.begin(kNs, false)) return;
  if (p.isKey(id)) p.remove(id);
  p.end();
  g_gen = g_gen + 1;
}

// ---- computation --------------------------------------------------------------

uint32_t generation() { return g_gen; }

const char* currencySymbol(const char* code) {
  if (!strcmp(code, "EUR")) return "€";
  if (!strcmp(code, "GBP")) return "£";
  if (!strcmp(code, "USD")) return "$";
  return code;
}

bool summarize(const char* meter_id, double reading, Summary& s) {
  s = Summary{};
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return false;
  Tariff t;
  if (!loadTariff(id, t, s.currency)) return false;
  s.tariff = true;
  struct tm lt;
  if (!net::localTime(lt)) {  // no date: only today's price is known
    s.price = NAN;
    return true;
  }
  s.time_ok = true;
  calc::Walk* w = new (std::nothrow) calc::Walk();
  if (!w) return true;
  calc::begin(*w, t, lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
  storage::forEachDay(id, onDay, w);
  calc::finish(*w, reading, s);
  delete w;
  return true;
}

void fillSummary(JsonObject o, const Summary& s) {
  o["currency"] = static_cast<const char*>(s.currency);  // copy: a const char[4] would be kept as a pointer
  o["time_ok"] = s.time_ok;
  o["recorded"] = s.data;
  putNum(o, "price", s.price, 4);
  putMoney(o, "base_month", s.base_month);
  putMoney(o, "today", s.today);
  putMoney(o, "month", s.month);
  if (s.month_partial) o["month_partial"] = true;
  putMoney(o, "prev_month", s.prev_month);
  putMoney(o, "avg_day", s.avg_day);
  o["avg_days"] = s.avg_days;
  JsonObject y = o["year"].to<JsonObject>();
  char d[11];
  if (s.time_ok) {
    dateOf(s.year_start, d);
    y["start"] = d;
    dateOf(s.year_end, d);
    y["end"] = d;
    dateOf(s.data_from, d);
    y["from"] = d;
  }
  y["days"] = s.year_days;
  y["elapsed"] = s.elapsed;
  if (s.method) y["method"] = s.method;
  else y["method"] = nullptr;
  putNum(y, "consumption", s.year_cons, 4);
  putMoney(y, "cost", s.year_cost);
  putNum(y, "forecast_consumption", s.forecast_cons, 4);
  putMoney(y, "forecast", s.forecast);
  putMoney(y, "advance_paid", s.advance_paid);
  putMoney(y, "advance_year", s.advance_year);
  putMoney(y, "balance", s.balance);
  if (s.note) o["note"] = s.note;
  else o["note"] = nullptr;
}

bool periodCost(const char* meter_id, double cons, time_t from_utc, time_t to_utc, double& out, char cur[4]) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return false;
  Tariff t;
  if (!loadTariff(id, t, cur)) return false;
  struct tm a, b;
  if (to_utc <= from_utc || !net::localTimeAt(from_utc, a) || !net::localTimeAt(to_utc, b)) return false;
  out = calc::periodCost(t, cons, dayNumber(a.tm_year + 1900, a.tm_mon + 1, a.tm_mday),
                         dayNumber(b.tm_year + 1900, b.tm_mon + 1, b.tm_mday), difftime(to_utc, from_utc) / 86400.0);
  return isfinite(out);
}

}  // namespace costs
