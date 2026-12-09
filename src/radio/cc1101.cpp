#include "cc1101.h"

#ifdef MS_BOARD_CUSTOM

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "spi_bus.h"

namespace radio {

namespace {
cc1101::RfConfig rfConfig(const ProfileParams& p) {
  return {p.frequency_hz, p.cc1101_bw, {p.sync[0], p.sync[1]}};
}
}  // namespace

Cc1101::Cc1101(const board::Profile& p)
    // FIFO drained while the frame is on air: no driver limit on the length (0)
    : p_(p), info_{"CC1101", 0, true, p.radio_dio1}, spi_(kRadioSpiHost), chip_(*this) {}

void Cc1101::begin() {
  if (begun_) return;
  pinMode(p_.radio_cs, OUTPUT);
  digitalWrite(p_.radio_cs, HIGH);
  spi_.begin(p_.radio_sck, p_.radio_miso, p_.radio_mosi, p_.radio_cs);
  if (p_.radio_dio1 >= 0) pinMode(p_.radio_dio1, INPUT);
  begun_ = true;
}

bool Cc1101::waitReady(uint32_t timeout_us) {
  if (digitalRead(p_.radio_miso) == LOW) return true;
  const uint32_t t0 = micros();
  while (micros() - t0 < timeout_us) {
    if (digitalRead(p_.radio_miso) == LOW) return true;
  }
  return false;
}

void Cc1101::access(uint8_t header, const uint8_t* tx, uint8_t* rx, size_t n) {
  spi_.beginTransaction(settings_);
  digitalWrite(p_.radio_cs, LOW);
  waitReady(500);  // the crystal always runs: normally no wait at all
  spi_.transfer(header);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t v = spi_.transfer(tx ? tx[i] : 0x00);
    if (rx) rx[i] = v;
  }
  digitalWrite(p_.radio_cs, HIGH);
  spi_.endTransaction();
}

// Datasheet 19.1.2: CS pulse, at least 40 us, then SRES with CS held low until
// SO goes low again. Also works right after power-on.
bool Cc1101::reset() {
  spi_.beginTransaction(settings_);
  digitalWrite(p_.radio_cs, LOW);
  delayMicroseconds(5);
  digitalWrite(p_.radio_cs, HIGH);
  delayMicroseconds(45);
  digitalWrite(p_.radio_cs, LOW);
  bool ok = waitReady(10000);
  if (ok) {
    spi_.transfer(cc1101::strobe::Sres);
    delayMicroseconds(50);
    ok = waitReady(10000);
  }
  digitalWrite(p_.radio_cs, HIGH);
  spi_.endTransaction();
  return ok;
}

// The radio task sleeps until the GDO line rises (ISR) or 1-2 ticks pass.
void Cc1101::waitIrq() { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2)); }

ProbeResult Cc1101::probe() {
  ProbeResult r;
  begin();
  const cc1101::Ident i = chip_.identify();
  version_ = r.version = i.version;
  r.spi_ok = i.answers;
  r.family_ok = i.is_cc1101;
  r.write_readback_ok = i.readback_ok;
  if (i.is_cc1101) r.family = "CC1101";
  return r;
}

WiringResult Cc1101::testWiring(const ProfileParams& p) {
  if (!configure(p)) return WiringResult::ChipSetup;
  for (int round = 0; round < 2; ++round) {
    chip_.gdoLevel(false);
    if (!lineIs(p_.radio_dio1, false)) return WiringResult::IrqNoSignal;
    chip_.gdoLevel(true);
    if (!lineIs(p_.radio_dio1, true)) return WiringResult::IrqNoSignal;
  }
  const bool rx = chip_.startRx();  // also returns the GDO lines to their receive function
  chip_.idle();
  return rx ? WiringResult::Ok : WiringResult::ChipSetup;
}

bool Cc1101::supports(const ProfileParams& p) const {
  // The modem settings are those of C and T mode (100 kbit/s, 16 bit sync).
  return p.cc1101_bw != 0 && p.bitrate_bps == 100000 && p.sync_len == 2 && p.frequency_hz >= 779000000UL &&
         p.frequency_hz <= 928000000UL;
}

void Cc1101::bandwidths(const ProfileParams& p, uint32_t& rx_hz, uint32_t& afc_hz) const {
  rx_hz = p.cc1101_bw ? cc1101::chanbwHz(p.cc1101_bw) / 2 : 0;
  afc_hz = 0;  // frequency offset compensation without a filter of its own
}

bool Cc1101::configure(const ProfileParams& p) { return chip_.configure(rfConfig(p)); }

bool Cc1101::startRx() {
  if (chip_.startRx()) return true;
  arm_fail_.reason = 2;
  arm_fail_.status = chip_.readStatus(cc1101::reg::Pktstatus);
  arm_fail_.mode = chip_.lastState();
  return false;
}

void Cc1101::learnOffset(int32_t hz) {
  constexpr int32_t step = cc1101::stepsToHz(1);
  chip_.learnOffset((hz + (hz < 0 ? -step : step) / 2) / step);
}

#ifdef MS_TEST_CC1101
Cc1101Test g_cc1101_test;

static void testSample(cc1101::Chip& chip) {
  static bool high = false;
  Cc1101Test& t = g_cc1101_test;
  const int16_t r = cc1101::rssiDbmX2(chip.stableStatus(cc1101::reg::Rssi));
  const int bin = (r / 2 + 120) / 10;
  ++t.samples;
  ++t.hist[bin < 0 ? 0 : (bin > 13 ? 13 : bin)];
  if (r < -85 * 2) { high = false; return; }
  Cc1101Test::Ev* e = &t.ev[(high ? t.events - 1 : t.events) % Cc1101Test::kEvents];
  if (!high) { e->ms = millis(); e->rssi_x2 = -300; ++t.events; high = true; }
  if (r > e->rssi_x2) {
    e->rssi_x2 = r;
    e->freqest = static_cast<int8_t>(chip.stableStatus(0x32));
    e->pktstatus = chip.readStatus(cc1101::reg::Pktstatus);
  }
}
#endif

PollEvent Cc1101::poll() {
#ifdef MS_TEST_CC1101
  testSample(chip_);
#endif
  if (chip_.frameWaiting()) return PollEvent::FrameStart;
  chip_.refreshIfIdle();
  return PollEvent::None;
}

ReadResult Cc1101::readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                             int16_t& rssi_dbm_x2) {
  static_assert(cc1101::Chip::kFirstBytes >= kLengthBytes, "first read must contain the length bytes");
  switch (chip_.readFrame(buf, cap, len_fn, ctx, len, rssi_dbm_x2)) {
    case cc1101::Read::Complete: return ReadResult::Complete;
    case cc1101::Read::HeaderInvalid: return ReadResult::HeaderInvalid;
    case cc1101::Read::Overrun: return ReadResult::Overrun;
    case cc1101::Read::Timeout: break;
  }
  return ReadResult::Timeout;
}

void Cc1101::snapshot(RegSnapshot& out) {
  constexpr size_t kStatus = 14;  // 0x30..0x3D
  static_assert(sizeof(out.data) >= cc1101::kRegCount + kStatus, "snapshot buffer too small");
  chip_.readRegs(0, out.data, cc1101::kRegCount);
  // Status registers have no burst read: one access each.
  for (uint8_t i = 0; i < kStatus; ++i) out.data[cc1101::kRegCount + i] = chip_.stableStatus(0x30 + i);
  out.len = cc1101::kRegCount + kStatus;
  out.mode = out.data[cc1101::kRegCount + cc1101::reg::Marcstate - 0x30] & 0x1F;
  out.alive = out.data[cc1101::kRegCount] == 0x00 &&
              out.data[cc1101::kRegCount + cc1101::reg::Version - 0x30] == version_;
}

}  // namespace radio

#endif
