#include "sx1276.h"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

namespace radio {

Sx1276::Sx1276(const board::Profile& p)
    // FIFO is drained while the frame is on air: no driver limit on frame
    // length (0), only the receive buffer of the caller bounds it.
    : p_(p), info_{"SX1276", 0, true, p.radio_dio1}, spi_(kRadioSpiHost) {}

void Sx1276::begin() {
  if (begun_) return;
  pinMode(p_.radio_cs, OUTPUT);
  digitalWrite(p_.radio_cs, HIGH);
  spi_.begin(p_.radio_sck, p_.radio_miso, p_.radio_mosi, p_.radio_cs);
  if (p_.radio_dio0 >= 0) pinMode(p_.radio_dio0, INPUT);
  if (p_.radio_dio1 >= 0) pinMode(p_.radio_dio1, INPUT);
  if (p_.radio_dio2 >= 0) pinMode(p_.radio_dio2, INPUT);
  if (p_.radio_tcxo_en >= 0) {
    // Boards with a TCXO (T3 V1.6.1 TCXO): its supply must be on before the
    // radio is reset, else the chip has no clock (LILYGO utilities.h).
    pinMode(p_.radio_tcxo_en, OUTPUT);
    digitalWrite(p_.radio_tcxo_en, HIGH);
    delay(5);
  }
  begun_ = true;
}

void Sx1276::hardReset() {
  if (p_.radio_rst < 0) return;
  // SX1276 datasheet 7.2.2: pull NRESET low for > 100 us, release, wait 5 ms.
  pinMode(p_.radio_rst, OUTPUT);
  digitalWrite(p_.radio_rst, LOW);
  delayMicroseconds(200);
  pinMode(p_.radio_rst, INPUT);  // release (open drain behaviour)
  delay(6);
}

uint8_t Sx1276::readReg(uint8_t addr) {
  spi_.beginTransaction(settings_);
  digitalWrite(p_.radio_cs, LOW);
  spi_.transfer(addr & 0x7F);
  const uint8_t v = spi_.transfer(0x00);
  digitalWrite(p_.radio_cs, HIGH);
  spi_.endTransaction();
  return v;
}

void Sx1276::writeReg(uint8_t addr, uint8_t value) {
  spi_.beginTransaction(settings_);
  digitalWrite(p_.radio_cs, LOW);
  spi_.transfer(addr | 0x80);
  spi_.transfer(value);
  digitalWrite(p_.radio_cs, HIGH);
  spi_.endTransaction();
}

void Sx1276::readBurst(uint8_t addr, uint8_t* buf, size_t len) {
  spi_.beginTransaction(settings_);
  digitalWrite(p_.radio_cs, LOW);
  spi_.transfer(addr & 0x7F);
  for (size_t i = 0; i < len; ++i) buf[i] = spi_.transfer(0x00);
  digitalWrite(p_.radio_cs, HIGH);
  spi_.endTransaction();
}

ProbeResult Sx1276::probe() {
  ProbeResult r;
  begin();
  hardReset();
  r.version = readReg(reg::Version);
  r.spi_ok = (r.version != 0x00 && r.version != 0xFF);
  r.family_ok = (r.version == kVersion);
  if (r.family_ok) r.family = "SX1276/77/78/79";
  if (r.spi_ok) {
    // Non-destructive write/readback test on the frequency LSB register while
    // the chip is in sleep/standby after reset (no RF activity), then restore.
    const uint8_t old = readReg(reg::FrfLsb);
    writeReg(reg::FrfLsb, 0x5A);
    const uint8_t a = readReg(reg::FrfLsb);
    writeReg(reg::FrfLsb, 0xA5);
    const uint8_t b = readReg(reg::FrfLsb);
    writeReg(reg::FrfLsb, old);
    r.write_readback_ok = (a == 0x5A && b == 0xA5);
  }
  return r;
}

WiringResult Sx1276::testWiring(const ProfileParams& prof) {
  if (p_.radio_rst >= 0) {
    writeReg(reg::SyncValue1, 0x5A);  // reset value 0x01
    hardReset();
    if (readReg(reg::SyncValue1) == 0x5A) return WiringResult::ResetNoEffect;
  }
  if (!configure(prof)) return WiringResult::ChipSetup;
  if (p_.radio_dio1 < 0) return WiringResult::Ok;  // FIFO polling
  // DIO1 = FifoLevel as in reception: fill the FIFO over SPI in standby (it is
  // never transmitted) and clear it again.
  for (int round = 0; round < 2; ++round) {
    writeReg(reg::IrqFlags2, flag2::FifoOverrun);  // clears the FIFO
    if (!lineIs(p_.radio_dio1, false)) return WiringResult::IrqNoSignal;
    for (int i = 0; i < kDefaultFifoThresh + 5; ++i) writeReg(reg::Fifo, 0x00);
    if (!(irqFlags2() & flag2::FifoLevel)) return WiringResult::ChipSetup;
    if (!lineIs(p_.radio_dio1, true)) return WiringResult::IrqNoSignal;
  }
  writeReg(reg::IrqFlags2, flag2::FifoOverrun);
  return lineIs(p_.radio_dio1, false) ? WiringResult::Ok : WiringResult::IrqNoSignal;
}

bool Sx1276::supports(const ProfileParams& p) const {
  // HF port 862-1020 MHz, FSK bit rate up to 300 kbit/s (datasheet 2.5.1, 4.2.1)
  return p.frequency_hz >= 862000000UL && p.frequency_hz <= 1020000000UL && p.bitrate_bps >= 1200 &&
         p.bitrate_bps <= 300000 && p.sync_len >= 1 && p.sync_len <= 3;
}

// Timeout check BEFORE reading the flag plus one final read after the
// timeout: if the task is preempted between "flag not set" and "timeout
// expired", the old version reported a false timeout (seen once per ~2000
// arms under network load, 2026-12-01).
bool Sx1276::waitFlag1(uint8_t mask, uint32_t timeout_ms) {
  const uint32_t t0 = micros();
  const uint32_t limit = timeout_ms * 1000;
  for (;;) {
    const bool expired = micros() - t0 > limit;
    if (irqFlags1() & mask) return true;
    if (expired) return false;
    delayMicroseconds(20);
  }
}

bool Sx1276::configure(const ProfileParams& prof) {
  // Mode changes FSK<->LoRa are only allowed in sleep. After reset the chip is
  // in FSK standby with LowFrequencyModeOn=1; 868 MHz needs the HF port.
  writeReg(reg::OpMode, opmode::Sleep);
  delay(1);
  // TCXO: clipped sine on XTA instead of a crystal, TcxoInputOn (bit 4) may
  // only change in sleep (datasheet RegTcxo 0x4B, reset value 0x09).
  if (p_.radio_tcxo_en >= 0) writeReg(reg::Tcxo, 0x19);
  writeReg(reg::OpMode, opmode::Standby);
  if (!waitFlag1(flag1::ModeReady, 20)) return false;

  const uint64_t frf = (static_cast<uint64_t>(prof.frequency_hz) << 19) / 32000000ULL;
  writeReg(reg::FrfMsb, static_cast<uint8_t>(frf >> 16));
  writeReg(reg::FrfMid, static_cast<uint8_t>(frf >> 8));
  writeReg(reg::FrfLsb, static_cast<uint8_t>(frf));

  // Bitrate = FXOSC / (BitRate + BitRateFrac/16)
  const uint32_t br16 = static_cast<uint32_t>((32000000ULL * 16ULL + prof.bitrate_bps / 2) / prof.bitrate_bps);
  const uint16_t br = static_cast<uint16_t>(br16 >> 4);
  writeReg(reg::BitrateMsb, static_cast<uint8_t>(br >> 8));
  writeReg(reg::BitrateLsb, static_cast<uint8_t>(br));
  writeReg(reg::BitrateFrac, static_cast<uint8_t>(br16 & 0x0F));

  const uint32_t fdev = static_cast<uint32_t>((static_cast<uint64_t>(prof.fdev_hz) << 19) / 32000000ULL);
  writeReg(reg::FdevMsb, static_cast<uint8_t>((fdev >> 8) & 0x3F));
  writeReg(reg::FdevLsb, static_cast<uint8_t>(fdev));

  writeReg(reg::RxBw, prof.reg_rxbw);
  writeReg(reg::AfcBw, prof.reg_afcbw);
#ifdef MS_TEST_AFC_HOLD
  afc_hold_ = strstr(prof.id, "_AFCHOLD") != nullptr;
  writeReg(reg::AfcFei, afcfei::AfcClear);  // same start value for both variants
  writeReg(reg::AfcFei, afc_hold_ ? 0x00 : afcfei::AfcAutoClearOn);
#else
  writeReg(reg::AfcFei, afcfei::AfcAutoClearOn);
#endif
  writeReg(reg::Lna, 0x23);             // G1 (max gain) + LnaBoostHf; AGC overrides gain
  writeReg(reg::RxConfig, 0x1E);        // AfcAutoOn, AgcAutoOn, trigger: PreambleDetect
  writeReg(reg::RssiConfig, 0x07);      // 256 sample smoothing
  writeReg(reg::PreambleDetect, 0xAA);  // on, 2 bytes, tolerance 10 chips
  // SyncConfig: AutoRestartRx off, preamble polarity 0x55, sync on, size-1
  writeReg(reg::SyncConfig, static_cast<uint8_t>(0x30 | ((prof.sync_len - 1) & 0x07)));
  for (uint8_t i = 0; i < prof.sync_len; ++i) writeReg(reg::SyncValue1 + i, prof.sync[i]);
  writeReg(reg::PacketConfig1, 0x00);   // fixed length, no DC-free, no HW CRC
  writeReg(reg::PacketConfig2, 0x40);   // packet mode, PayloadLength MSB = 0
  writeReg(reg::PayloadLength, 0x00);   // 0 in fixed mode => unlimited length
  writeReg(reg::FifoThresh, kDefaultFifoThresh);
  writeReg(reg::DioMapping1, 0x00);     // DIO0 PayloadReady(unused), DIO1 FifoLevel, DIO2 FifoFull

  // Image calibration for the selected band (datasheet 2.1.3.8), in standby.
  writeReg(reg::ImageCal, static_cast<uint8_t>(readReg(reg::ImageCal) | 0x40));
  const uint32_t t0 = millis();
  while (readReg(reg::ImageCal) & 0x20) {
    if (millis() - t0 > 50) return false;
    delay(1);
  }

  // Readback check of the essential registers.
  return readReg(reg::RxBw) == prof.reg_rxbw && readReg(reg::SyncValue1) == prof.sync[0] &&
         readReg(reg::BitrateMsb) == static_cast<uint8_t>(br >> 8) && readReg(reg::PayloadLength) == 0;
}

bool Sx1276::isReceiving() {
  const uint8_t m = readReg(reg::OpMode) & 0x07;
  return m == opmode::Rx || m == opmode::FsRx;
}

void Sx1276::standby() { writeReg(reg::OpMode, opmode::Standby); }

// The AFC result stays in RegAfc and keeps the receiver detuned until the next
// AFC run. AfcAutoClearOn only acts once a preamble was detected, so a
// correction caused by noise has to be removed before waiting for the next one.
void Sx1276::clearAfc() {
#ifdef MS_TEST_AFC_HOLD
  if (afc_hold_) return;
#endif
  writeReg(reg::AfcFei, afcfei::AfcAutoClearOn | afcfei::AfcClear);
}

void Sx1276::latchAfc() {
  uint8_t b[2];
  readBurst(reg::AfcMsb, b, sizeof(b));
  const int16_t steps = static_cast<int16_t>((b[0] << 8) | b[1]);
  afc_hz_ = static_cast<int32_t>(static_cast<int64_t>(steps) * 32000000 / (1 << 19));  // FSTEP = 61.035 Hz
}

void Sx1276::setFifoThreshold(uint8_t t) { writeReg(reg::FifoThresh, t & 0x3F); }

bool Sx1276::startRx() {
  preamble_pending_ = false;
  writeReg(reg::OpMode, opmode::Standby);
  writeReg(reg::IrqFlags2, flag2::FifoOverrun);  // writing 1 clears FIFO + overrun
  writeReg(reg::FifoThresh, kDefaultFifoThresh);
  clearAfc();
  writeReg(reg::OpMode, opmode::Rx);
  // Observed on hardware (2026-12-01): with RxTrigger=PreambleDetect the
  // chip reports FSRX (0x04) until the first trigger and RX (0x05) afterwards;
  // ModeReady is only set once RSSI sampling starts. Both modes mean "armed".
  // Require PLL lock and one of the two modes.
  const uint32_t t0 = micros();
  uint8_t reason = 0;
  if (!waitFlag1(flag1::PllLock, 5)) {
    reason = 1;  // no PLL lock
  } else {
    last_arm_us_ = micros() - t0;
    if (!isReceiving()) reason = 2;  // unexpected OpMode
  }
  if (reason == 0) return true;
  arm_fail_.reason = reason;
  arm_fail_.status = irqFlags1();
  arm_fail_.mode = readReg(reg::OpMode);
  return false;
}

void Sx1276::restartRx() {
  clearAfc();
  // RestartRxWithoutPllLock: new AGC/AFC cycle, receiver stays in RX.
  writeReg(reg::RxConfig, 0x1E | 0x40);
}

int16_t Sx1276::rssiDbmX2() { return -static_cast<int16_t>(readReg(reg::RssiValue)); }

PollEvent Sx1276::poll() {
  const uint8_t fl2 = irqFlags2();
  if (fl2 & flag2::FifoLevel) {
    preamble_pending_ = false;
    return PollEvent::FrameStart;
  }
  if (fl2 & flag2::FifoOverrun) return PollEvent::Overrun;
  // A preamble without sync word locks AGC/AFC on noise; restart the
  // demodulator if it persists over two polls (>= 5 ms, far longer than
  // preamble + sync of a real frame).
  const uint8_t fl1 = irqFlags1();
  const bool pre = (fl1 & flag1::PreambleDetect) && !(fl1 & flag1::SyncAddressMatch);
  if (pre && preamble_pending_) {
    latchAfc();
    restartRx();
    preamble_pending_ = false;
    return PollEvent::PreambleRestart;
  }
  preamble_pending_ = pre;
  return PollEvent::None;
}

ReadResult Sx1276::readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                             int16_t& rssi_dbm_x2) {
  // Precondition: FifoLevel is set (>= 16 bytes in FIFO).
  constexpr size_t kBurst = kDefaultFifoThresh + 1;
  constexpr int64_t kStallTimeoutUs = 20000;  // no FIFO progress -> abort
  static_assert(kBurst >= kLengthBytes, "first burst must contain the length bytes");
  len = 0;
  rssi_dbm_x2 = rssiDbmX2();  // signal is on air right now
  if (cap < kBurst) return ReadResult::HeaderInvalid;

  latchAfc();
  readBurst(reg::Fifo, buf, kBurst);
  size_t got = kBurst;
  const size_t total = len_fn(buf, got, ctx);
  if (total == 0 || total > cap) return ReadResult::HeaderInvalid;

  uint8_t thresh = kDefaultFifoThresh;
  int64_t last_progress = esp_timer_get_time();
  while (got < total) {
    const size_t want = (total - got) < kBurst ? (total - got) : kBurst;
    if (want - 1 != thresh) {
      thresh = static_cast<uint8_t>(want - 1);
      setFifoThreshold(thresh);
    }
    const uint8_t fl2 = irqFlags2();
    if (fl2 & flag2::FifoOverrun) return ReadResult::Overrun;
    if (fl2 & flag2::FifoLevel) {
      readBurst(reg::Fifo, buf + got, want);
      got += want;
      last_progress = esp_timer_get_time();
      continue;
    }
    if (esp_timer_get_time() - last_progress > kStallTimeoutUs) return ReadResult::Timeout;
    // Sleep until FifoLevel rises again (ISR) or ~1-2 ticks pass. 16 bytes
    // take 1.28 ms, the FIFO (64 bytes) fills in 5.1 ms.
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
  }
  len = static_cast<uint16_t>(total);
  return ReadResult::Complete;
}

void Sx1276::snapshot(RegSnapshot& out) {
  static_assert(sizeof(out.data) >= 0x45, "snapshot buffer too small");
  out.data[0] = 0;  // FIFO is not read (would consume data)
  for (uint8_t a = 1; a < 0x44; ++a) out.data[a] = readReg(a);
  out.data[0x44] = readReg(reg::BitrateFrac);
  out.len = 0x45;
  out.mode = out.data[reg::OpMode];
  out.alive = out.data[reg::Version] == kVersion;
}

}  // namespace radio
