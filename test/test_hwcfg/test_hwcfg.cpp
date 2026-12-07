// Unit tests for lib/hwcfg (radio wiring of self-built hardware).
#include <unity.h>

#include "../flash_wear_stub.h"

#include "hwcfg.h"

#include <string.h>

using namespace hwcfg;

static RadioConfig sx1276() {
  RadioConfig c;
  c.chip = Chip::Sx1276;
  c.sck = 5; c.miso = 19; c.mosi = 27; c.cs = 18; c.rst = 23; c.irq = 33;
  return c;
}
static RadioConfig sx1262() {
  RadioConfig c;
  c.chip = Chip::Sx1262;
  c.sck = 9; c.miso = 11; c.mosi = 10; c.cs = 8; c.rst = 12; c.irq = 14; c.busy = 13; c.tcxo_code = 2;
  return c;
}
static RadioConfig cc1101() {
  RadioConfig c;
  c.chip = Chip::Cc1101;
  c.sck = 18; c.miso = 19; c.mosi = 23; c.cs = 5; c.irq = 4;
  return c;
}
// 34..39 input only, 6..11 flash (classic ESP32 rules, shortened)
static const char* check(int pin, bool out, void*) {
  if (pin >= 6 && pin <= 11) return "flash";
  if (out && pin >= 34) return "input only";
  return nullptr;
}

void test_chip_names() {
  Chip c = Chip::None;
  TEST_ASSERT_TRUE(parseChip("sx1262", c));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::Sx1262), static_cast<int>(c));
  TEST_ASSERT_TRUE(parseChip("cc1101", c));
  TEST_ASSERT_EQUAL_STRING("CC1101", toString(c));
  TEST_ASSERT_FALSE(parseChip("none", c));
  TEST_ASSERT_FALSE(parseChip("SX1278", c));
  TEST_ASSERT_FALSE(parseChip(nullptr, c));
}

void test_tcxo_codes() {
  uint8_t code = 99;
  TEST_ASSERT_TRUE(tcxoCodeFromDecivolt(18, code));
  TEST_ASSERT_EQUAL(2, code);
  TEST_ASSERT_TRUE(tcxoCodeFromDecivolt(33, code));
  TEST_ASSERT_EQUAL(7, code);
  TEST_ASSERT_TRUE(tcxoCodeFromDecivolt(0, code));
  TEST_ASSERT_EQUAL(0, code);
  TEST_ASSERT_FALSE(tcxoCodeFromDecivolt(16, code));
  TEST_ASSERT_FALSE(tcxoCodeFromDecivolt(50, code));
  TEST_ASSERT_EQUAL(18, tcxoDecivolt(2));
  TEST_ASSERT_EQUAL(0, tcxoDecivolt(200));
}

void test_validate_ok() {
  TEST_ASSERT_TRUE(validate(sx1276(), check, nullptr).ok());
  TEST_ASSERT_TRUE(validate(sx1262(), nullptr, nullptr).ok());
  RadioConfig c = sx1276();  // reset and interrupt are optional on the SX1276
  c.rst = c.irq = -1;
  TEST_ASSERT_TRUE(validate(c, check, nullptr).ok());
}

void test_validate_missing() {
  TEST_ASSERT_EQUAL_STRING("chip", validate(RadioConfig{}, check, nullptr).field);
  RadioConfig c = sx1276();
  c.miso = -1;
  TEST_ASSERT_EQUAL_STRING("miso", validate(c, check, nullptr).field);
  c = sx1262();
  c.busy = -1;
  TEST_ASSERT_EQUAL_STRING("busy", validate(c, nullptr, nullptr).field);
  c = sx1262();
  c.irq = -1;
  TEST_ASSERT_EQUAL_STRING("irq", validate(c, nullptr, nullptr).field);
}

void test_validate_pins() {
  RadioConfig c = sx1276();
  c.irq = c.cs;
  Problem p = validate(c, check, nullptr);
  TEST_ASSERT_EQUAL_STRING("irq", p.field);
  TEST_ASSERT_EQUAL(18, p.pin);
  c = sx1276();
  c.cs = 34;  // input only, CS must drive
  TEST_ASSERT_EQUAL_STRING("cs", validate(c, check, nullptr).field);
  c = sx1276();
  c.irq = 34;  // input only is fine for the interrupt
  TEST_ASSERT_TRUE(validate(c, check, nullptr).ok());
  c.sck = 6;
  TEST_ASSERT_EQUAL_STRING("sck", validate(c, check, nullptr).field);
  c = sx1276();
  c.rxen = 100;
  TEST_ASSERT_EQUAL_STRING("rxen", validate(c, nullptr, nullptr).field);
}

void test_unused_fields() {
  RadioConfig c = sx1262();
  c.chip = Chip::Sx1276;
  TEST_ASSERT_FALSE(usesPin(c, 13));  // BUSY does not exist on the SX1276
  clearUnused(c);
  TEST_ASSERT_EQUAL(-1, c.busy);
  TEST_ASSERT_EQUAL(0, c.tcxo_code);
  TEST_ASSERT_TRUE(usesPin(sx1262(), 13));
  TEST_ASSERT_FALSE(usesPin(sx1262(), -1));
  TEST_ASSERT_FALSE(usesPin(RadioConfig{}, 5));
}

void test_sd_card() {
  SdConfig s;
  TEST_ASSERT_FALSE(s.connected());
  TEST_ASSERT_TRUE(validate(s, check, nullptr).ok());  // no card reader
  TEST_ASSERT_FALSE(usesPin(s, -1));
  s.sck = 14;
  TEST_ASSERT_EQUAL_STRING("miso", validate(s, check, nullptr).field);  // all four or none
  s.miso = 34; s.mosi = 15; s.cs = 13;
  TEST_ASSERT_TRUE(validate(s, check, nullptr).ok());
  TEST_ASSERT_TRUE(usesPin(s, 13));
  TEST_ASSERT_FALSE(usesPin(s, 12));
  s.cs = 35;
  TEST_ASSERT_EQUAL_STRING("input only", validate(s, check, nullptr).text);
  s.cs = 14;
  Problem p = validate(s, check, nullptr);
  TEST_ASSERT_EQUAL_STRING("cs", p.field);
  TEST_ASSERT_EQUAL(14, p.pin);
}

void test_trial_commit() {
  Store s;
  bool ch = false;
  TEST_ASSERT_FALSE(bootStep(s, false, ch));
  TEST_ASSERT_FALSE(ch);
  propose(s, sx1276());
  TEST_ASSERT_TRUE(bootStep(s, false, ch));
  TEST_ASSERT_TRUE(ch);
  TEST_ASSERT_EQUAL(static_cast<int>(Phase::Trying), static_cast<int>(s.trial.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::None), static_cast<int>(s.active.chip));
  commit(s);
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::Sx1276), static_cast<int>(s.active.chip));
  TEST_ASSERT_EQUAL(static_cast<int>(Phase::None), static_cast<int>(s.trial.phase));
  TEST_ASSERT_FALSE(bootStep(s, true, ch));  // a later crash does not touch the active wiring
  TEST_ASSERT_FALSE(ch);
}

void test_trial_crash_keeps_previous() {
  Store s;
  bool ch;
  s.active = sx1276();
  propose(s, sx1262());
  TEST_ASSERT_TRUE(bootStep(s, true, ch));  // the crash was before the candidate was used
  TEST_ASSERT_FALSE(bootStep(s, true, ch));
  TEST_ASSERT_TRUE(ch);
  TEST_ASSERT_EQUAL(static_cast<int>(Phase::Failed), static_cast<int>(s.trial.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(Reason::Crashed), static_cast<int>(s.trial.reason));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::Sx1276), static_cast<int>(s.active.chip));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::Sx1262), static_cast<int>(s.candidate.chip));  // kept for a retry
  TEST_ASSERT_FALSE(bootStep(s, false, ch));
  TEST_ASSERT_FALSE(ch);
}

void test_trial_discard() {
  Store s;
  bool ch;
  s.active = sx1276();
  TEST_ASSERT_FALSE(discard(s));
  propose(s, sx1262());
  TEST_ASSERT_FALSE(discard(s));  // not started yet
  TEST_ASSERT_TRUE(bootStep(s, false, ch));
  TEST_ASSERT_FALSE(discard(s));  // in use
  fail(s, Reason::NoResponse);
  TEST_ASSERT_TRUE(discard(s));
  TEST_ASSERT_EQUAL(static_cast<int>(Phase::None), static_cast<int>(s.trial.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::None), static_cast<int>(s.candidate.chip));
  TEST_ASSERT_EQUAL(static_cast<int>(Chip::Sx1276), static_cast<int>(s.active.chip));
  TEST_ASSERT_FALSE(bootStep(s, true, ch));
}

void test_trial_interrupted() {
  Store s;
  bool ch;
  propose(s, sx1276());
  for (int i = 0; i < kMaxAttempts; ++i) TEST_ASSERT_TRUE(bootStep(s, false, ch));
  TEST_ASSERT_FALSE(bootStep(s, false, ch));
  TEST_ASSERT_EQUAL(static_cast<int>(Reason::Interrupted), static_cast<int>(s.trial.reason));
  propose(s, sx1276());  // retry starts fresh
  TEST_ASSERT_TRUE(bootStep(s, false, ch));
  TEST_ASSERT_EQUAL(1, s.trial.attempts);
  TEST_ASSERT_EQUAL(static_cast<int>(Reason::None), static_cast<int>(s.trial.reason));
}

void test_cc1101() {
  TEST_ASSERT_TRUE(validate(cc1101(), check, nullptr).ok());
  RadioConfig c = cc1101();
  c.irq = -1;
  TEST_ASSERT_EQUAL_STRING("irq", validate(c, check, nullptr).field);
  c = cc1101();  // left over from another chip
  c.rst = c.cs;
  c.busy = 13;
  TEST_ASSERT_TRUE(validate(c, check, nullptr).ok());
  TEST_ASSERT_FALSE(usesPin(c, 13));
  clearUnused(c);
  TEST_ASSERT_EQUAL(-1, c.rst);
  TEST_ASSERT_EQUAL(-1, c.busy);
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_chip_names);
  RUN_TEST(test_tcxo_codes);
  RUN_TEST(test_validate_ok);
  RUN_TEST(test_validate_missing);
  RUN_TEST(test_validate_pins);
  RUN_TEST(test_unused_fields);
  RUN_TEST(test_cc1101);
  RUN_TEST(test_sd_card);
  RUN_TEST(test_trial_commit);
  RUN_TEST(test_trial_crash_keeps_previous);
  RUN_TEST(test_trial_discard);
  RUN_TEST(test_trial_interrupted);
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
