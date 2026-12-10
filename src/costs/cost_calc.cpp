#include "cost_calc.h"

#include <stdio.h>
#include <string.h>

namespace costs {

int32_t dayNumber(int y, int m, int d) {  // H. Hinnant, days_from_civil
  y -= m <= 2;
  const int32_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
  const uint32_t doy = (153 * static_cast<uint32_t>(m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<uint32_t>(d) - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

void civil(int32_t z, int& y, int& m, int& d) {  // civil_from_days
  z += 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint32_t doe = static_cast<uint32_t>(z - era * 146097);
  const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint32_t mp = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y = static_cast<int>(yoe) + era * 400 + (m <= 2);
}

void dateOf(int32_t dn, char out[11]) {
  int y, m, d;
  civil(dn, y, m, d);
  snprintf(out, 11, "%04d-%02d-%02d", y, m, d);
}

int daysIn(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return d[m - 1];
}

namespace calc {

const Period* at(const Tariff& t, int32_t dn) {
  const Period* r = nullptr;
  for (uint8_t i = 0; i < t.n; ++i)
    if (t.p[i].from <= dn) r = &t.p[i];
  return r;
}
double unitPrice(const Tariff& t, const Period* q) { return q ? (q->price + q->extra) * t.factor : NAN; }
double basePerDay(const Period* q) { return q ? q->base * 12.0 / 365.0 : 0; }

void begin(Walk& w, const Tariff& t, int y, int m, int d) {
  w = Walk{};
  w.t = &t;
  w.y = y;
  w.m = m;
  w.d = d;
  w.today = dayNumber(y, m, d);
  w.month_start = dayNumber(y, m, 1);
  w.prev_start = m == 1 ? dayNumber(y - 1, 12, 1) : dayNumber(y, m - 1, 1);
  int sy = y;  // billing year containing today
  if (m < t.ps_month || (m == t.ps_month && d < t.ps_day)) --sy;
  w.year_start = dayNumber(sy, t.ps_month, t.ps_day);
  w.year_next = dayNumber(sy + 1, t.ps_month, t.ps_day);
}

void add(Walk& w, const Day& r) {
  if (!r.has_value) return;
  const int32_t dn = dayNumber(static_cast<int>(r.date / 10000), static_cast<int>(r.date / 100 % 100),
                               static_cast<int>(r.date % 100));
  if (dn > w.today) return;  // clock went back: ignore future rows
  double cons;
  int32_t gap = 0;
  const bool partial = !w.have_prev;
  if (partial) {
    cons = r.last - r.first;  // first recorded day: only from its first telegram
    w.first_value = dn;
  } else {
    cons = r.last - w.prev_last;  // since the last value, also across days without reception
    gap = dn - w.prev_dn - 1;
    if (gap < 0) gap = 0;
    if (!w.data_from) w.data_from = dn;
  }
  w.any = true;
  if (cons < 0) cons = 0;  // meter change or reset: no negative costs
  const Period* q = at(*w.t, dn);
  const double c = q ? cons * unitPrice(*w.t, q) : 0;
  if (dn == w.today) w.today_cc += c;
  if (dn >= w.month_start) w.month_cc += c;
  if (dn >= w.prev_start && dn < w.month_start) w.prev_cc += c;
  if (dn >= w.year_start) {
    w.year_cc += c;
    w.year_cons += cons;
  }
  if (!partial && dn < w.today) {
    const uint8_t i = static_cast<uint8_t>((w.r_head + w.r_n) % Walk::kRing);
    w.r_cons[i] = cons;
    w.r_cost[i] = c + basePerDay(q) * (1 + gap);
    w.r_days[i] = static_cast<uint16_t>(1 + gap);
    if (w.r_n < Walk::kRing) w.r_n++;
    else w.r_head = static_cast<uint8_t>((w.r_head + 1) % Walk::kRing);
  }
  w.have_prev = true;
  w.prev_last = r.last;
  w.prev_dn = dn;
}

void finish(const Walk& w, double reading, Summary& s) {
  {  // start from scratch, keep what the caller set
    Summary f;
    f.tariff = s.tariff;
    f.time_ok = s.time_ok;
    memcpy(f.currency, s.currency, sizeof(f.currency));
    s = f;
  }
  const Tariff& t = *w.t;
  const Period* now = at(t, w.today);
  s.price = unitPrice(t, now);
  s.base_month = now ? now->base : NAN;
  const double bpd = basePerDay(now);
  s.year_start = w.year_start;
  s.year_end = w.year_next - 1;
  s.year_days = static_cast<uint16_t>(w.year_next - w.year_start);
  s.elapsed = static_cast<uint16_t>(w.today - w.year_start + 1);
  s.data = w.any;

  if (w.any && now) {
    s.today = w.today_cc + bpd;
    s.month = w.month_cc + now->base * w.d / daysIn(w.y, w.m);
    s.month_partial = w.first_value > w.month_start;
    if (w.first_value < w.prev_start) {  // a value before the previous month: it is complete
      const Period* pq = at(t, w.prev_start + 14);
      s.prev_month = w.prev_cc + (pq ? pq->base : 0);
    }
  }
  double avg_cons = NAN;
  if (w.r_n) {
    double cost = 0, cons = 0;
    uint32_t days = 0;
    for (uint8_t i = 0; i < w.r_n; ++i) {
      const uint8_t k = static_cast<uint8_t>((w.r_head + i) % Walk::kRing);
      cost += w.r_cost[k];
      cons += w.r_cons[k];
      days += w.r_days[k];
    }
    s.avg_day = cost / days;
    s.avg_days = static_cast<uint16_t>(days);
    avg_cons = cons / days;
  }

  // consumption since the start of the billing year
  int32_t from = w.year_start;
  double cons = NAN, cons_cost = NAN;
  const bool covered = (w.first_value && w.first_value < w.year_start) ||
                       (w.data_from && w.data_from <= w.year_start + 1);
  if (covered) {
    s.method = "days";  // recording covers the whole billing year
    cons = w.year_cons;
    cons_cost = w.year_cc;
  } else if (isfinite(t.start_reading) && isfinite(reading)) {
    s.method = "reading";  // reading now minus reading at the start, today's price
    cons = reading - t.start_reading;
    cons_cost = cons * s.price;
  } else if (w.any) {
    s.method = "partial";  // only the recorded part of the year
    cons = w.year_cons;
    cons_cost = w.year_cc;
    if (w.first_value > from) from = w.first_value;
    s.note = "partial";
  }
  s.data_from = from;
  if (isfinite(cons) && cons < 0) {
    s.note = "meter_change";  // reading below the start reading
    s.method = nullptr;
    cons = NAN;
  }
  if (isfinite(cons) && now) {
    s.year_cons = cons;
    s.year_cost = cons_cost + bpd * s.elapsed;
    const int32_t observed = w.today - from + 1 > 0 ? w.today - from + 1 : 1;
    const double per_day = isfinite(avg_cons) && observed < 14 ? avg_cons : cons / observed;
    const int32_t rest = s.year_days - s.elapsed;
    const int32_t missing = from - w.year_start;  // days before the data start, estimated like the rest
    s.forecast_cons = cons + per_day * (rest + missing);
    s.forecast = s.year_cost + per_day * (rest + missing) * s.price + bpd * rest;
    if (observed < 14 && !s.note) s.note = "short";
  }
  if (t.advance > 0) {
    const int k = static_cast<int>(floor((s.elapsed - 1) / (s.year_days / 12.0))) + 1;
    s.advance_paid = t.advance * (k < 12 ? k : 12);
    s.advance_year = t.advance * 12;
    if (isfinite(s.forecast)) s.balance = s.advance_year - s.forecast;
  }
}

double periodCost(const Tariff& t, double cons, int32_t d0, int32_t d1, double span_days) {
  const int32_t n = d1 - d0 + 1;
  if (n < 1 || n > 400 || !(span_days > 0)) return NAN;
  double unit = 0, base = 0;
  for (int32_t dn = d0; dn <= d1; ++dn) {
    const Period* q = at(t, dn);
    unit += q ? unitPrice(t, q) : 0;
    base += basePerDay(q);
  }
  if (cons < 0) cons = 0;
  return cons * unit / n + base / n * span_days;
}

}  // namespace calc
}  // namespace costs
