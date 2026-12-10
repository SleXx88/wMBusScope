#pragma once
// Pure cost computation of one meter (1.0.0, D64): no NVS, no files, no
// clock. costs.cpp loads the tariff, asks for the local date and feeds the
// recorded days; test/test_costs feeds synthetic days and checks the
// figures against values computed independently (scratchpad JS port of the
// former browser computation, see docs/dev/TEST_REPORT.md).

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace costs {

constexpr size_t kMaxTariffs = 4;  // price periods per meter (tariff changes)

// Costs of one meter. NAN = not available (no recorded days, no valid time,
// no tariff for today ...). Money in the configured currency.
struct Summary {
  bool tariff = false;   // an enabled tariff exists
  bool time_ok = false;  // local date known (NTP)
  bool data = false;     // recorded daily values exist
  char currency[4] = "EUR";
  double price = NAN;       // (price + extra) x factor per unit of the meter, today
  double base_month = NAN;  // fixed fee per month, today
  double today = NAN;       // today so far, with the fixed fee of the day
  double month = NAN;       // running month, fixed fee pro rata
  bool month_partial = false;  // recording started during this month
  double prev_month = NAN;  // previous month (only if recorded completely)
  double avg_day = NAN;     // average per day over the last 30 full days
  uint16_t avg_days = 0;
  // billing year
  int32_t year_start = 0, year_end = 0, data_from = 0;  // day numbers (see dayNumber)
  uint16_t year_days = 0, elapsed = 0;
  const char* method = nullptr;  // "days" | "reading" | "partial" | nullptr
  const char* note = nullptr;    // "meter_change" | "short" | "partial" | nullptr
  double year_cons = NAN, year_cost = NAN, forecast_cons = NAN, forecast = NAN;
  double advance_paid = NAN, advance_year = NAN, balance = NAN;  // balance > 0: refund
};

// Day number of a calendar date (days since 1970-01-01), and back.
int32_t dayNumber(int y, int m, int d);
void civil(int32_t dn, int& y, int& m, int& d);
void dateOf(int32_t dn, char out[11]);  // "YYYY-MM-DD"
int daysIn(int y, int m);

namespace calc {

struct Period {
  int32_t from;  // day number, INT32_MIN = open start
  double price, extra, base;
};
struct Tariff {
  bool enabled = false;
  Period p[kMaxTariffs];
  uint8_t n = 0;
  double factor = 1, advance = 0, start_reading = NAN;
  uint8_t ps_month = 1, ps_day = 1;  // start of the billing year
};

const Period* at(const Tariff& t, int32_t dn);  // period valid on that day, nullptr if none
double unitPrice(const Tariff& t, const Period* q);  // (price + extra) x factor, NAN without period
double basePerDay(const Period* q);                  // monthly fee x 12 / 365

// One recorded day (storage::DayRow without the radio statistics).
struct Day {
  uint32_t date;  // local YYYYMMDD
  double first, last;
  bool has_value;
};

struct Walk {
  const Tariff* t = nullptr;
  int y = 0, m = 0, d = 0;  // today
  int32_t today = 0, month_start = 0, prev_start = 0, year_start = 0, year_next = 0;
  bool have_prev = false;
  double prev_last = 0;
  int32_t prev_dn = 0;
  int32_t first_value = 0, data_from = 0;  // first row with a value / first with a predecessor
  bool any = false;
  double today_cc = 0, month_cc = 0, prev_cc = 0, year_cc = 0, year_cons = 0;
  // last 30 full days: consumption, cost with fixed fee, days (1 + days without reception)
  static constexpr uint8_t kRing = 30;
  double r_cons[kRing], r_cost[kRing];
  uint16_t r_days[kRing];
  uint8_t r_n = 0, r_head = 0;
};

void begin(Walk& w, const Tariff& t, int y, int m, int d);
void add(Walk& w, const Day& r);  // oldest first
// Fills everything but tariff, time_ok and currency.
void finish(const Walk& w, double reading, Summary& s);
// Cost of `cons` units used between day d0 and day d1 (inclusive, local
// dates) lasting `span_days`: consumption spread evenly over the days, each
// at its price, fixed fee per day. NAN if the span is not sensible.
double periodCost(const Tariff& t, double cons, int32_t d0, int32_t d1, double span_days);

}  // namespace calc
}  // namespace costs
