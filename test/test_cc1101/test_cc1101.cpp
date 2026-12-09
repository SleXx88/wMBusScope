// Unit tests for lib/cc1101 against a simulated chip. The simulation follows
// the datasheet (FIFO, packet length, states) and reproduces the errata that
// matter for reception. It says nothing about radio performance.
#include <unity.h>

#include "../flash_wear_stub.h"

#include "cc1101_core.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

using namespace cc1101;

static uint32_t g_seed = 1;
static uint32_t rnd() {
  g_seed = g_seed * 1664525u + 1013904223u;
  return g_seed >> 8;
}

struct Sim final : Bus {
  static constexpr uint32_t kByteUs = 80;  // 100 kbit/s
  uint8_t regs[0x2F];
  uint8_t partnum = 0x00, version = 0x14;
  bool present = true, drop_writes = false, pll_fails = false;
  uint8_t state = marc::Idle;
  uint32_t now = 1000;
  uint32_t state_until = 0;  // calibration end
  uint8_t state_next = marc::Idle;
  // on air
  const uint8_t* frame = nullptr;
  size_t frame_len = 0;
  size_t air_stop = SIZE_MAX;  // receiver delivers no further bytes (hang)
  uint32_t next_byte = 0;
  bool synced = false;
  size_t rx_count = 0;
  uint8_t fifo[66];
  size_t fill = 0;
  bool overflow = false;
  bool dup = false;  // errata: FIFO emptied while receiving
  uint8_t last = 0;
  // faults and bookkeeping
  uint32_t glitch_every = 0, status_reads = 0;
  uint32_t jitter_us = 0;  // extra delay after a sleep (other tasks)
  bool irq_wired = true;
  bool line_before = false;
  int forbidden = 0, bad_flush = 0, srx = 0, sleeps = 0;
  uint8_t pktstatus_extra = 0;
  int carrier_offset = 0;  // steps of FSCTRL0

  Sim() { defaults(); }
  void defaults() {
    memset(regs, 0, sizeof(regs));
    regs[0x00] = 0x29; regs[0x01] = 0x2E; regs[0x02] = 0x3F; regs[0x03] = 0x07;
    regs[0x04] = 0xD3; regs[0x05] = 0x91; regs[0x06] = 0xFF; regs[0x07] = 0x04; regs[0x08] = 0x45;
  }
  void air(const uint8_t* f, size_t n, uint32_t in_us) {
    frame = f;
    frame_len = n;
    next_byte = now + in_us + kByteUs;
    rx_count = 0;
  }
  bool line() const {
    const uint8_t cfg = regs[reg::Iocfg0];
    if (cfg == 0x2F) return false;
    if (cfg == 0x6F) return true;
    return fill >= 4u * ((regs[reg::Fifothr] & 0x0F) + 1);
  }
  void step(uint32_t us) {
    const uint32_t end = now + us;
    while (now != end) {
      ++now;
      if (state_until && now >= state_until) {
        state = state_next;
        state_until = 0;
      }
      if (frame && now >= next_byte) {
        next_byte += kByteUs;
        if (state != marc::Rx) {
          if (!synced) frame = nullptr;  // sync word missed
          continue;
        }
        if (rx_count >= air_stop) continue;
        synced = true;
        const uint8_t b = rx_count < frame_len ? frame[rx_count] : static_cast<uint8_t>(rnd());
        ++rx_count;
        if (fill >= 65) {
          overflow = true;
          state = marc::RxOverflow;
          continue;
        }
        fifo[fill++] = b;
        if ((regs[reg::Pktctrl0] & 3) == 0 && (rx_count & 0xFF) == regs[reg::Pktlen]) state = marc::Idle;
      }
    }
  }
  void command(uint8_t c) {
    switch (c) {
      case strobe::Scal: state = 0x05; state_until = now + 735; state_next = marc::Idle; regs[reg::Fscal1] = pll_fails ? 0x3F : 0x11; break;
      case strobe::Srx: ++srx; state = 0x08; state_until = now + 800; state_next = marc::Rx; synced = false; rx_count = 0; break;
      case strobe::Sidle: if (state != marc::RxOverflow) state = marc::Idle; state_until = 0; synced = false; break;
      case strobe::Sfrx:
        if (state != marc::Idle && state != marc::RxOverflow) ++bad_flush;
        fill = 0; overflow = false; dup = false; state = marc::Idle;
        break;
      default: ++forbidden;  // STX, SFSTXON, SPWD, ...
    }
  }
  void access(uint8_t h, const uint8_t* tx, uint8_t* rx, size_t n) override {
    step(6);
    const uint8_t a = h & 0x3F;
    const bool rd = h & hdr::Read, burst = h & hdr::Burst;
    if (!present) {
      if (rx) memset(rx, 0xFF, n);
      return;
    }
    if (a >= 0x30 && a <= 0x3D && !(rd && burst)) {
      TEST_ASSERT_EQUAL(0, n);
      command(a);
      return;
    }
    if (a >= 0x3E && !rd) ++forbidden;  // TX FIFO, PATABLE
    for (size_t i = 0; i < n; ++i) {
      step(2);
      if (a == reg::Fifo) {
        if (dup) {
          rx[i] = last;
          dup = false;
        } else if (fill == 0) {
          rx[i] = 0xEE;  // underflow
        } else {
          rx[i] = last = fifo[0];
          memmove(fifo, fifo + 1, --fill);
          if (fill == 0 && state == marc::Rx) dup = true;
        }
      } else if (a >= 0x30) {
        uint8_t v = 0;
        if (a == reg::Partnum) v = partnum;
        else if (a == reg::Version) v = version;
        else if (a == reg::Rssi) v = 0xC4;
        else if (a == reg::Freqest) v = static_cast<uint8_t>(carrier_offset - static_cast<int8_t>(regs[reg::Fsctrl0]));
        else if (a == reg::Marcstate) v = state;
        else if (a == reg::Rxbytes) v = static_cast<uint8_t>(fill | (overflow ? 0x80 : 0));
        else if (a == reg::Pktstatus) v = static_cast<uint8_t>((synced ? 0x08 : 0) | pktstatus_extra);
        if ((a == reg::Marcstate || a == reg::Rxbytes) && glitch_every && ++status_reads % glitch_every == 0)
          v ^= static_cast<uint8_t>(1 + rnd() % 0x7F);
        rx[i] = v;
      } else {
        TEST_ASSERT_LESS_THAN(sizeof(regs), a + i);
        if (rd) rx[i] = regs[a + i];
        else if (!drop_writes) regs[a + i] = tx[i];
      }
    }
  }
  bool reset() override {
    step(300);
    if (!present) return false;
    defaults();
    state = marc::Idle;
    state_until = 0;
    fill = 0;
    overflow = synced = dup = false;
    return true;
  }
  uint32_t us() override { return now; }
  void delayUs(uint32_t d) override { step(d); }
  void waitIrq() override {
    ++sleeps;
    // An edge since the last sleep is a pending notification.
    bool prev = false;
    for (uint32_t i = 0; i < 2000; ++i) {
      if (irq_wired && line() && !prev) break;
      prev = line();
      step(1);
    }
    if (jitter_us) step(rnd() % jitter_us);
  }
};

static const RfConfig kRf = {868950000, 0x07, {0x54, 0x3D}};

static size_t fixedLen(const uint8_t*, size_t n, void* ctx) {
  TEST_ASSERT_EQUAL(Chip::kFirstBytes, n);
  return *static_cast<size_t*>(ctx);
}

static uint8_t g_air[440], g_buf[440];

// Receive one frame as the radio task does; returns the read result.
static Read receive(Sim& s, Chip& c, size_t total, uint16_t& len, int16_t& rssi) {
  for (size_t i = 0; i < total; ++i) g_air[i] = static_cast<uint8_t>(rnd());
  memset(g_buf, 0, sizeof(g_buf));
  TEST_ASSERT_TRUE(c.startRx());
  s.air(g_air, total, 500);
  for (int i = 0; i < 20 && !c.frameWaiting(); ++i) s.waitIrq();
  TEST_ASSERT_TRUE(c.frameWaiting());
  return c.readFrame(g_buf, sizeof(g_buf), fixedLen, &total, len, rssi);
}

void test_register_values() {
  uint8_t im[kImageLen];
  registerImage(kRf, im);
  // AN067 appendix D
  TEST_ASSERT_EQUAL_HEX8(0x21, im[reg::Freq2]);
  TEST_ASSERT_EQUAL_HEX8(0x6B, im[reg::Freq2 + 1]);
  TEST_ASSERT_EQUAL_HEX8(0xD0, im[reg::Freq2 + 2]);
  TEST_ASSERT_EQUAL_HEX8(0x54, im[reg::Sync1]);
  TEST_ASSERT_EQUAL_HEX8(0x3D, im[reg::Sync1 + 1]);
  TEST_ASSERT_EQUAL_HEX8(0x7C, im[reg::Mdmcfg4]);
  TEST_ASSERT_EQUAL_HEX8(0x04, im[0x11]);
  TEST_ASSERT_EQUAL_HEX8(0x44, im[0x15]);  // DEVIATN
  TEST_ASSERT_EQUAL_HEX8(0x18, im[0x18]);  // MCSM0
  TEST_ASSERT_EQUAL_HEX8(0x2E, im[0x19]);  // FOCCFG
  TEST_ASSERT_EQUAL_HEX8(0xBF, im[0x1A]);  // BSCFG
  TEST_ASSERT_EQUAL_HEX8(0x43, im[0x1B]);  // AGCCTRL2
  TEST_ASSERT_EQUAL_HEX8(0xB5, im[0x1D]);  // AGCCTRL0
  TEST_ASSERT_EQUAL_HEX8(0xB6, im[0x21]);  // FREND1
  TEST_ASSERT_EQUAL_HEX8(0xEA, im[0x23]);  // FSCAL3
  TEST_ASSERT_EQUAL_HEX8(0x1F, im[0x26]);  // FSCAL0
  TEST_ASSERT_EQUAL(232142, chanbwHz(0x07));
  TEST_ASSERT_EQUAL(325000, chanbwHz(0x05));
  TEST_ASSERT_EQUAL(-148, rssiDbmX2(0x00));
  TEST_ASSERT_EQUAL(-60 - 148, rssiDbmX2(0xC4));  // -104 dBm
}

void test_identify() {
  for (uint8_t v : {0x14, 0x04, 0x17}) {
    Sim s;
    s.version = v;
    Chip c(s);
    const Ident i = c.identify();
    TEST_ASSERT_TRUE(i.answers && i.is_cc1101 && i.readback_ok);
    TEST_ASSERT_EQUAL_HEX8(0x2F, s.regs[reg::Iocfg0]);  // no clock output on the interrupt line
    TEST_ASSERT_EQUAL_HEX8(0x2F, s.regs[reg::Iocfg2]);
    TEST_ASSERT_EQUAL(0, s.forbidden);
  }
  Sim none;
  none.present = false;
  TEST_ASSERT_FALSE(Chip(none).identify().answers);
  Sim other;
  other.partnum = 0x80;
  const Ident o = Chip(other).identify();
  TEST_ASSERT_TRUE(o.answers);
  TEST_ASSERT_FALSE(o.is_cc1101);
  Sim mosi;  // answers, but nothing written arrives
  mosi.drop_writes = true;
  const Ident m = Chip(mosi).identify();
  TEST_ASSERT_TRUE(m.is_cc1101);
  TEST_ASSERT_FALSE(m.readback_ok);
}

void test_configure() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  TEST_ASSERT_TRUE(c.startRx());
  TEST_ASSERT_TRUE(c.receiving());
  TEST_ASSERT_UINT32_WITHIN(200, 850, c.lastArmUs());
  TEST_ASSERT_TRUE(c.idle());
  TEST_ASSERT_FALSE(c.receiving());
  Sim bad;
  bad.drop_writes = true;
  TEST_ASSERT_FALSE(Chip(bad).configure(kRf));
  Sim pll;
  pll.pll_fails = true;
  TEST_ASSERT_FALSE(Chip(pll).configure(kRf));
  Sim none;
  none.present = false;
  TEST_ASSERT_FALSE(Chip(none).configure(kRf));
  TEST_ASSERT_FALSE(Chip(none).startRx());  // returns, does not hang
}

void test_gdo_levels() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  c.gdoLevel(true);
  TEST_ASSERT_TRUE(s.line());
  TEST_ASSERT_EQUAL_HEX8(s.regs[reg::Iocfg0], s.regs[reg::Iocfg2]);
  c.gdoLevel(false);
  TEST_ASSERT_FALSE(s.line());
  TEST_ASSERT_TRUE(c.startRx());
  TEST_ASSERT_EQUAL_HEX8(0x00, s.regs[reg::Iocfg0]);
  TEST_ASSERT_EQUAL_HEX8(0x00, s.regs[reg::Iocfg2]);
}

// Every frame length, with corrupted status reads and delays by other tasks.
void test_all_lengths() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  s.glitch_every = 7;
  s.jitter_us = 1500;
  for (size_t total = 4; total <= sizeof(g_buf); ++total) {
    uint16_t len = 0;
    int16_t rssi = 0;
    const Read r = receive(s, c, total, len, rssi);
    char msg[40];
    snprintf(msg, sizeof(msg), "total=%u", static_cast<unsigned>(total));
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Read::Complete), static_cast<int>(r), msg);
    TEST_ASSERT_EQUAL_MESSAGE(total, len, msg);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(g_air, g_buf, total, msg);
    TEST_ASSERT_EQUAL(-208, rssi);
  }
  TEST_ASSERT_EQUAL(0, s.forbidden);
  TEST_ASSERT_EQUAL(0, s.bad_flush);
}

// The chip ends the frame itself: no noise bytes, no overflow afterwards.
void test_chip_stops_at_frame_end() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  for (size_t total : {40, 255, 257, 300, 435}) {
    uint16_t len;
    int16_t rssi;
    TEST_ASSERT_EQUAL(static_cast<int>(Read::Complete), static_cast<int>(receive(s, c, total, len, rssi)));
    s.step(1000);
    TEST_ASSERT_EQUAL(total, s.rx_count);
    TEST_ASSERT_EQUAL(marc::Idle, s.state);
  }
}

// Delays beyond the FIFO: an overrun is reported, a wrong frame never.
void test_overrun() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  s.jitter_us = 9000;
  int overruns = 0, complete = 0;
  for (int i = 0; i < 150; ++i) {
    const size_t total = 30 + rnd() % 400;
    uint16_t len = 0;
    int16_t rssi;
    const Read r = receive(s, c, total, len, rssi);
    if (r == Read::Complete) {
      ++complete;
      TEST_ASSERT_EQUAL(total, len);
      TEST_ASSERT_EQUAL_MEMORY(g_air, g_buf, total);
    } else {
      TEST_ASSERT_EQUAL(static_cast<int>(Read::Overrun), static_cast<int>(r));
      ++overruns;
    }
  }
  TEST_ASSERT_GREATER_THAN(0, overruns);
  TEST_ASSERT_GREATER_THAN(0, complete);
  s.jitter_us = 0;  // and the receiver recovers
  uint16_t len;
  int16_t rssi;
  TEST_ASSERT_EQUAL(static_cast<int>(Read::Complete), static_cast<int>(receive(s, c, 200, len, rssi)));
}

void test_header_and_timeout() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  uint16_t len;
  int16_t rssi;
  TEST_ASSERT_EQUAL(static_cast<int>(Read::HeaderInvalid), static_cast<int>(receive(s, c, 0, len, rssi)));
  for (size_t stop : {10, 60, 195}) {  // receiver hangs in the middle and near the end
    s.air_stop = stop;
    const uint32_t t0 = s.now;
    TEST_ASSERT_EQUAL(static_cast<int>(Read::Timeout), static_cast<int>(receive(s, c, 200, len, rssi)));
    TEST_ASSERT_EQUAL(0, len);
    TEST_ASSERT_LESS_THAN(60000, s.now - t0);
  }
  s.air_stop = SIZE_MAX;
  TEST_ASSERT_EQUAL(static_cast<int>(Read::Complete), static_cast<int>(receive(s, c, 200, len, rssi)));
}

void test_idle_refresh() {
  Sim s;
  Chip c(s);
  TEST_ASSERT_TRUE(c.configure(kRf));
  TEST_ASSERT_TRUE(c.startRx());
  TEST_ASSERT_FALSE(c.refreshIfIdle());
  s.step(Chip::kRefreshUs + 1);
  const int n = s.srx;
  s.pktstatus_extra = 0x40;  // carrier: wait
  TEST_ASSERT_FALSE(c.refreshIfIdle());
  s.pktstatus_extra = 0x08;  // sync word: never
  TEST_ASSERT_FALSE(c.refreshIfIdle());
  s.pktstatus_extra = 0;
  TEST_ASSERT_TRUE(c.refreshIfIdle());
  TEST_ASSERT_EQUAL(n + 1, s.srx);
  TEST_ASSERT_TRUE(c.receiving());
  TEST_ASSERT_FALSE(c.refreshIfIdle());
  s.step(2 * Chip::kRefreshUs + 1);
  s.pktstatus_extra = 0x40;  // permanent carrier does not block it for ever
  TEST_ASSERT_TRUE(c.refreshIfIdle());
}

void test_offset_tracker() {
  OffsetTracker t;
  t.add(48);
  t.add(48);
  TEST_ASSERT_EQUAL(0, t.value());  // too few frames
  t.add(47);
  TEST_ASSERT_EQUAL(48, t.value());
  for (int v : {50, 45, 52, 49}) t.add(v);  // senders differ: no change
  TEST_ASSERT_EQUAL(48, t.value());
  t.add(-90);  // single outliers do not count
  t.add(110);
  TEST_ASSERT_EQUAL(48, t.value());
  for (int i = 0; i < 9; ++i) t.add(-20);
  TEST_ASSERT_EQUAL(-20, t.value());
  for (int i = 0; i < 9; ++i) t.add(200);
  TEST_ASSERT_EQUAL(OffsetTracker::kLimit, t.value());
  TEST_ASSERT_EQUAL(76171, stepsToHz(48));
  TEST_ASSERT_EQUAL(-76171, stepsToHz(-48));
}

void test_offset_correction() {
  Sim s;
  Chip c(s);
  s.carrier_offset = 48;
  TEST_ASSERT_TRUE(c.configure(kRf));
  uint16_t len;
  int16_t rssi;
  for (int i = 0; i < 3; ++i) {
    TEST_ASSERT_EQUAL(static_cast<int>(Read::Complete), static_cast<int>(receive(s, c, 60, len, rssi)));
    TEST_ASSERT_EQUAL(48, c.frameOffset());
    TEST_ASSERT_EQUAL(0, c.correction());
    c.learnOffset(c.frameOffset());
  }
  TEST_ASSERT_TRUE(c.startRx());
  TEST_ASSERT_EQUAL(48, static_cast<int8_t>(s.regs[reg::Fsctrl0]));
  TEST_ASSERT_EQUAL(static_cast<int>(Read::Complete), static_cast<int>(receive(s, c, 60, len, rssi)));
  TEST_ASSERT_EQUAL(48, c.frameOffset());  // total offset, independent of the correction
  TEST_ASSERT_TRUE(c.configure(kRf));      // profile change keeps it
  TEST_ASSERT_EQUAL(48, static_cast<int8_t>(s.regs[reg::Fsctrl0]));
  TEST_ASSERT_EQUAL(48, c.correction());
}

static void runAll() {
  UNITY_BEGIN();
  RUN_TEST(test_register_values);
  RUN_TEST(test_identify);
  RUN_TEST(test_configure);
  RUN_TEST(test_gdo_levels);
  RUN_TEST(test_all_lengths);
  RUN_TEST(test_chip_stops_at_frame_end);
  RUN_TEST(test_overrun);
  RUN_TEST(test_header_and_timeout);
  RUN_TEST(test_idle_refresh);
  RUN_TEST(test_offset_tracker);
  RUN_TEST(test_offset_correction);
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
