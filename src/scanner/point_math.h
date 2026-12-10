#pragma once
// Exact decimal arithmetic of measuring points (D67): readings of a point
// are int64 in micro units (1e-6 of the meter unit), so 128.450 + 2.350 is
// 130.800 exactly. Header only and free of Arduino, so test/test_point can
// check it on the device.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace scanner {

constexpr int64_t kMicro = 1000000;
constexpr int64_t kMaxMicro = 9000000000000000LL;  // |value| < 9e9 units

inline int64_t pow10i(int n) {
  int64_t r = 1;
  while (n-- > 0) r *= 10;
  return r;
}

// Decimals needed to show u exactly (0..6).
inline int microDecimals(int64_t u) {
  if (u < 0) u = -u;
  int k = 6;
  while (k > 0 && u % 10 == 0) {
    u /= 10;
    --k;
  }
  return k;
}

// mantissa x 10^exp10 + off (micro units), exact: the result keeps the finer
// precision of both (water 0.001 m3 + offset 128.45 -> 3 decimals).
inline void addMicro(int64_t& m, int8_t& e, int64_t off) {
  if (!off) return;
  const int k = microDecimals(off);
  const int8_t te = e < -k ? e : static_cast<int8_t>(-k);
  if (e > te) m *= pow10i(e - te);
  m += (-6 - te >= 0) ? off * pow10i(-6 - te) : off / pow10i(te + 6);
  e = te;
}

// "128,450", "128.45", "-0.5", "77" -> micro units. At most 12 integer
// digits and 6 decimals; nothing else (no exponent, no thousands separator).
inline bool parseMicro(const char* s, int64_t& out) {
  if (!s) return false;
  while (*s == ' ') ++s;
  bool neg = false;
  if (*s == '-' || *s == '+') neg = *s++ == '-';
  int64_t ip = 0, fp = 0;
  int nd = 0, nf = 0;
  for (; *s >= '0' && *s <= '9'; ++s) {
    if (++nd > 12) return false;
    ip = ip * 10 + (*s - '0');
  }
  if (*s == '.' || *s == ',') {
    ++s;
    for (; *s >= '0' && *s <= '9'; ++s) {
      if (++nf > 6) return false;
      fp = fp * 10 + (*s - '0');
    }
  }
  while (*s == ' ') ++s;
  if (*s || (!nd && !nf)) return false;
  out = ip * kMicro + fp * pow10i(6 - nf);
  if (neg) out = -out;
  return true;
}

// Micro units -> "130.8" (exact, at least min_dec decimals, at most 6).
inline void formatMicro(int64_t u, char* out, size_t cap, int min_dec = 0) {
  int dec = microDecimals(u);
  if (dec < min_dec) dec = min_dec > 6 ? 6 : min_dec;
  const bool neg = u < 0;
  const uint64_t a = neg ? static_cast<uint64_t>(-u) : static_cast<uint64_t>(u);
  const unsigned long long ip = a / kMicro;
  const unsigned long long fp = (a % kMicro) / static_cast<uint64_t>(pow10i(6 - dec));
  if (dec)
    snprintf(out, cap, "%s%llu.%0*llu", neg ? "-" : "", ip, dec, fp);
  else
    snprintf(out, cap, "%s%llu", neg ? "-" : "", ip);
}

// mantissa x 10^exp10 -> micro units (rounded towards zero below 1e-6).
inline int64_t toMicro(int64_t m, int8_t e) {
  return e >= -6 ? m * pow10i(6 + e) : m / pow10i(-6 - e);
}

}  // namespace scanner
