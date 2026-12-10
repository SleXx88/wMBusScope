// Unit tests for the cost computation (src/costs/cost_calc.cpp, D64).
//
// Scenario A is synthetic (60 recorded days, two days without reception, a
// price change, factor 1.2, billing year from 15 October). The expected values
// come from the former browser computation of 1.0.0 before D64 (web/app.js at
// commit 15deeaf, costStats) run on the same rows, i.e. from an independent
// implementation. The other scenarios are worked out by hand (comments).
#include <unity.h>

#include "../flash_wear_stub.h"

#include "../../src/costs/cost_calc.cpp"

using namespace costs;
using namespace costs::calc;

static const Day kRowsA[] = {
  {20261010, 100.0000, 100.1000, true},
  {20261011, 100.1000, 100.2200, true},
  {20261012, 100.2200, 100.3600, true},
  {20261013, 100.3600, 100.5200, true},
  {20261014, 100.5200, 100.7000, true},
  {20261015, 100.7000, 100.8000, true},
  {20261016, 100.8000, 100.9200, true},
  {20261017, 100.9200, 101.0600, true},
  {20261018, 101.0600, 101.2200, true},
  {20261019, 101.2200, 101.4000, true},
  {20261020, 101.4000, 101.5000, true},
  {20261021, 101.5000, 101.6200, true},
  {20261022, 101.6200, 101.7600, true},
  {20261023, 101.7600, 101.9200, true},
  {20261024, 101.9200, 102.1000, true},
  {20261025, 102.1000, 102.2000, true},
  {20261026, 102.2000, 102.3200, true},
  {20261027, 102.3200, 102.4600, true},
  {20261028, 102.4600, 102.6200, true},
  {20261029, 102.6200, 102.8000, true},
  {20261030, 102.8000, 102.9000, true},
  {20261031, 102.9000, 103.0200, true},
  {20261101, 103.0200, 103.1600, true},
  {20261102, 103.1600, 103.3200, true},
  {20261103, 103.3200, 103.5000, true},
  {20261104, 103.5000, 103.6000, true},
  {20261105, 103.6000, 103.7200, true},
  {20261106, 103.7200, 103.8600, true},
  {20261107, 103.8600, 104.0200, true},
  {20261108, 104.0200, 104.2000, true},
  {20261109, 104.2000, 104.3000, true},
  {20261110, 104.3000, 104.4200, true},
  {20261111, 104.4200, 104.5600, true},
  {20261112, 104.5600, 104.7200, true},
  {20261113, 104.7200, 104.9000, true},
  {20261114, 104.9000, 105.0000, true},
  {20261115, 105.0000, 105.1200, true},
  {20261116, 105.1200, 105.2600, true},
  {20261117, 105.2600, 105.4200, true},
  {20261118, 105.4200, 105.6000, true},
  {20261119, 105.6000, 105.7000, true},
  {20261122, 106.4400, 106.5600, true},
  {20261123, 106.5600, 106.7000, true},
  {20261124, 106.7000, 106.8600, true},
  {20261125, 106.8600, 107.0400, true},
  {20261126, 107.0400, 107.1400, true},
  {20261127, 107.1400, 107.2600, true},
  {20261128, 107.2600, 107.4000, true},
  {20261129, 107.4000, 107.5600, true},
  {20261130, 107.5600, 107.7400, true},
  {20261201, 107.7400, 107.8400, true},
  {20261202, 107.8400, 107.9600, true},
  {20261203, 107.9600, 108.1000, true},
  {20261204, 108.1000, 108.2600, true},
  {20261205, 108.2600, 108.4400, true},
  {20261206, 108.4400, 108.5400, true},
  {20261207, 108.5400, 108.6600, true},
  {20261208, 108.6600, 108.8000, true},
  {20261209, 108.8000, 108.9600, true},
  {20261210, 108.9600, 109.1400, true},
};

// Unity on the device has no double precision: compare here, report both values.
static void approx(double expected, double actual, const char* what) {
  char m[96];
  snprintf(m, sizeof(m), "%s: expected %.6f, got %.6f", what, expected, actual);
  TEST_ASSERT_TRUE_MESSAGE(isfinite(actual) && fabs(expected - actual) < 1e-5, m);
}

static Tariff tariffA() {
  Tariff t;
  t.enabled = true;
  t.n = 2;
  t.p[0] = {INT32_MIN, 2.0, 3.0, 10.0};
  t.p[1] = {dayNumber(2026, 11, 1), 2.5, 3.0, 12.0};
  t.factor = 1.2;
  t.advance = 30;
  t.ps_month = 10;
  t.ps_day = 15;
  return t;
}

void test_day_numbers() {
  TEST_ASSERT_EQUAL_INT32(0, dayNumber(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT32(11017, dayNumber(2000, 3, 1));
  TEST_ASSERT_EQUAL_INT32(20797, dayNumber(2026, 12, 10));
  for (int32_t dn = 10000; dn < 30000; dn += 37) {  // round trip
    int y, m, d;
    civil(dn, y, m, d);
    TEST_ASSERT_EQUAL_INT32(dn, dayNumber(y, m, d));
  }
  char b[11];
  dateOf(dayNumber(2028, 2, 29), b);
  TEST_ASSERT_EQUAL_STRING("2028-02-29", b);
}

// A: recorded days cover the whole billing year so far (method "days").
void test_days_against_browser() {
  const Tariff t = tariffA();
  static Walk w;
  begin(w, t, 2026, 12, 10);
  for (const Day& r : kRowsA) add(w, r);
  Summary s;
  finish(w, NAN, s);
  approx(1.582521, s.today, "today");
  approx(13.110968, s.month, "month");
  approx(43.152, s.prev_month, "prev_month");
  approx(1.413396, s.avg_day, "avg_day");
  TEST_ASSERT_EQUAL_UINT16(32, s.avg_days);
  TEST_ASSERT_EQUAL_STRING("days", s.method);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2026, 10, 15), s.year_start);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2027, 10, 14), s.year_end);
  TEST_ASSERT_EQUAL_UINT16(57, s.elapsed);
  TEST_ASSERT_EQUAL_UINT16(365, s.year_days);
  approx(8.44, s.year_cons, "year_cons");
  approx(76.799671, s.year_cost, "year_cost");
  approx(499.309053, s.forecast, "forecast");
  approx(54.045614, s.forecast_cons, "forecast_cons");
  approx(60.0, s.advance_paid, "advance_paid");
  approx(-139.309053, s.balance, "balance");
  approx(6.6, s.price, "price");  // (2.5 + 3) x 1.2
  TEST_ASSERT_NULL(s.note);
}

// B: no recording, reading now 12.5, at the start 10; 2 per unit, 6 per month.
// cost = 2.5 x 2 + 6 x 12 / 365 x 344 = 72.857534
// forecast = cost + 2.5 / 344 x 21 x 2 + 6 x 12 / 365 x 21 = 77.305233
void test_reading() {
  Tariff t;
  t.enabled = true;
  t.n = 1;
  t.p[0] = {INT32_MIN, 2.0, 0.0, 6.0};
  t.start_reading = 10;
  static Walk w;
  begin(w, t, 2026, 12, 10);
  Summary s;
  finish(w, 12.5, s);
  TEST_ASSERT_EQUAL_STRING("reading", s.method);
  approx(72.857534, s.year_cost, "year_cost");
  approx(77.305233, s.forecast, "forecast");
  TEST_ASSERT_FALSE(isfinite(s.today));  // nothing recorded
  TEST_ASSERT_FALSE(isfinite(s.balance));  // no advance
  // meter change: reading below the start reading
  finish(w, 9.0, s);
  TEST_ASSERT_EQUAL_STRING("meter_change", s.note);
  TEST_ASSERT_NULL(s.method);
  TEST_ASSERT_FALSE(isfinite(s.year_cost));
}

// C: recording only since 1 December, 0.2 per day, price 1, no reading at the
// start: the recorded part counts (method "partial"), the 334 days before and
// the 21 left are estimated with the average of the full days (0.2):
// forecast = 2.0 + 0.2 x 355 = 73.0
void test_partial() {
  Tariff t;
  t.enabled = true;
  t.n = 1;
  t.p[0] = {INT32_MIN, 1.0, 0.0, 0.0};
  static Walk w;
  begin(w, t, 2026, 12, 10);
  double v = 50.0;
  for (uint32_t d = 1; d <= 10; ++d) {
    add(w, Day{20261200 + d, v, v + 0.2, true});
    v += 0.2;
  }
  Summary s;
  finish(w, NAN, s);
  TEST_ASSERT_EQUAL_STRING("partial", s.method);
  TEST_ASSERT_EQUAL_STRING("partial", s.note);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2026, 12, 1), s.data_from);
  approx(2.0, s.year_cost, "year_cost");
  approx(73.0, s.forecast, "forecast");
  approx(2.0, s.month, "month");
  TEST_ASSERT_FALSE(s.month_partial);
  TEST_ASSERT_FALSE(isfinite(s.prev_month));  // previous month not recorded
}

// D: billing year across the turn of the year and in a leap year.
void test_billing_year() {
  Tariff t;
  t.enabled = true;
  t.n = 1;
  t.p[0] = {INT32_MIN, 1.0, 0.0, 0.0};
  t.ps_month = 7;
  t.ps_day = 1;
  static Walk w;
  begin(w, t, 2027, 2, 3);
  Summary s;
  finish(w, NAN, s);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2026, 7, 1), s.year_start);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2027, 6, 30), s.year_end);
  TEST_ASSERT_EQUAL_UINT16(218, s.elapsed);
  t.ps_month = 3;
  begin(w, t, 2028, 2, 29);
  finish(w, NAN, s);
  TEST_ASSERT_EQUAL_INT32(dayNumber(2027, 3, 1), s.year_start);
  TEST_ASSERT_EQUAL_UINT16(366, s.year_days);
  TEST_ASSERT_EQUAL_UINT16(366, s.elapsed);
  TEST_ASSERT_NULL(s.method);  // no data, no start reading
}

// E: mail period from 1 to 10 December (9.5 days), 10 units; price 1 until
// 4 December, 3 from 5 December, 10 per month: 10 x (4 x 1 + 6 x 3) / 10
// + 10 x 12 / 365 x 9.5 = 25.123288
void test_period_cost() {
  Tariff t;
  t.enabled = true;
  t.n = 2;
  t.p[0] = {INT32_MIN, 1.0, 0.0, 10.0};
  t.p[1] = {dayNumber(2026, 12, 5), 3.0, 0.0, 10.0};
  approx(25.123288, periodCost(t, 10, dayNumber(2026, 12, 1), dayNumber(2026, 12, 10), 9.5), "period");
  TEST_ASSERT_FALSE(isfinite(periodCost(t, 10, dayNumber(2026, 12, 10), dayNumber(2026, 12, 1), 1)));
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_day_numbers);
  RUN_TEST(test_days_against_browser);
  RUN_TEST(test_reading);
  RUN_TEST(test_partial);
  RUN_TEST(test_billing_year);
  RUN_TEST(test_period_cost);
  UNITY_END();
}

#ifdef ARDUINO
#include <Arduino.h>
void setup() {
  delay(2000);
  runAll();
}
void loop() {}
#else
int main() {
  runAll();
  return 0;
}
#endif
