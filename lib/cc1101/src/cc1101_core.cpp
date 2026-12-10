#include "cc1101_core.h"

#include <string.h>

namespace cc1101 {
namespace {

constexpr uint8_t kGdoRxThreshold = 0x00;  // HIGH while the RX FIFO holds >= FIFO_THR bytes
constexpr uint8_t kGdoLow = 0x2F;          // "HW to 0"
constexpr uint8_t kGdoHigh = 0x6F;         // the same, inverted
constexpr uint8_t kLenFixed = 0x00;        // PKTCTRL0: no whitening, no CRC
constexpr uint8_t kLenInfinite = 0x02;
constexpr size_t kMinThreshold = 4;
constexpr uint8_t kOverflow = 0x80;        // RXBYTES bit 7
constexpr uint8_t kFifoMax = 65;           // 64 bytes + prefetch byte (errata)
constexpr uint32_t kStallUs = 20000;       // no new byte while sleeping
constexpr uint32_t kTailStallUs = 2000;    // no new byte in the short wait at the end
// TEST2..TEST0: AN067; 0x81/0x35 are the values for filters up to 325 kHz.
constexpr uint8_t kTest[3] = {0x81, 0x35, 0x09};

}  // namespace

uint32_t frequencyWord(uint32_t hz) { return static_cast<uint32_t>((static_cast<uint64_t>(hz) << 16) / kXtalHz); }

uint32_t chanbwHz(uint8_t c) { return kXtalHz / (8UL * (4 + (c & 0x03)) << ((c >> 2) & 0x03)); }

int16_t rssiDbmX2(uint8_t raw) { return static_cast<int16_t>(static_cast<int8_t>(raw)) - 2 * 74; }

void OffsetTracker::add(int steps) {
  v_[pos_] = static_cast<int16_t>(steps);
  pos_ = (pos_ + 1) % kSamples;
  if (n_ < kSamples) ++n_;
  if (n_ < kMinSamples) return;
  int16_t s[kSamples];
  for (size_t i = 0; i < n_; ++i) {  // insertion sort
    size_t j = i;
    for (; j > 0 && s[j - 1] > v_[i]; --j) s[j] = s[j - 1];
    s[j] = v_[i];
  }
  int m = s[n_ / 2];
  if (m > kLimit) m = kLimit;
  if (m < -kLimit) m = -kLimit;
  const int d = m - value_;
  if (d >= kMinChange || d <= -kMinChange) value_ = static_cast<int8_t>(m);
}

// AN067 appendix D (radio link B, RX) with these differences:
//   IOCFG2     0x00  both GDO lines carry the FIFO threshold: either one can be wired
//   FIFOTHR    0x00  4 bytes: the length field decides early (AN067 9.3); raised while reading
//   PKTCTRL1   0x00  no appended status bytes
//   PKTCTRL0   0x02  infinite length until the length is known (AN067 7.4)
//   MDMCFG4          channel filter from the profile
//   MDMCFG2    0x06  16/16 sync bits + carrier sense, as in both reference receivers (docs/dev/WMBUS.md)
void registerImage(const RfConfig& c, uint8_t image[kImageLen]) {
  const uint32_t f = frequencyWord(c.frequency_hz);
  const uint8_t v[kImageLen] = {
      kGdoRxThreshold, 0x2E, kGdoRxThreshold, 0x00,                                          // IOCFG2..0, FIFOTHR
      c.sync[0], c.sync[1], 0xFF, 0x00, kLenInfinite,                                        // SYNC, PKTLEN, PKTCTRL1..0
      0x00, 0x00, 0x08, 0x00,                                                                // ADDR, CHANNR, FSCTRL1..0
      static_cast<uint8_t>(f >> 16), static_cast<uint8_t>(f >> 8), static_cast<uint8_t>(f),  // FREQ2..0
      static_cast<uint8_t>((c.chanbw << 4) | 0x0C), 0x04, 0x06, 0x22, 0xF8,                  // MDMCFG4..0 (103 kBaud)
      0x44,                                                                                  // DEVIATN (38 kHz)
      0x07, 0x00, 0x18,                                                                      // MCSM2..0 (calibrate IDLE->RX)
      0x2E, 0xBF, 0x43, 0x09, 0xB5,                                                          // FOCCFG, BSCFG, AGCCTRL2..0
      0x87, 0x6B, 0xFB,                                                                      // WOR (unused)
      0xB6, 0x10,                                                                            // FREND1..0
      0xEA, 0x2A, 0x00, 0x1F};                                                               // FSCAL3..0
  memcpy(image, v, kImageLen);
}

uint8_t Chip::readReg(uint8_t addr) {
  uint8_t v = 0;
  b_.access(addr | hdr::Read, nullptr, &v, 1);
  return v;
}

uint8_t Chip::readStatus(uint8_t addr) {
  uint8_t v = 0;
  b_.access(addr | hdr::Read | hdr::Burst, nullptr, &v, 1);
  return v;
}

void Chip::readRegs(uint8_t addr, uint8_t* out, size_t n) { b_.access(addr | hdr::Read | hdr::Burst, nullptr, out, n); }

uint8_t Chip::stableStatus(uint8_t addr) {
  uint8_t v = readStatus(addr);
  for (int i = 0; i < 6; ++i) {
    const uint8_t again = readStatus(addr);
    if (again == v) break;
    v = again;
  }
  return v;
}

// Until the chip is known only headers are sent that neither an SX127x nor an
// SX126x can take for a transmit command (0x83, 0xD1 and 0xD2 would be TX
// commands of the SX126x, so no plain register reads here).
Ident Chip::identify() {
  Ident r;
  const bool ready = b_.reset();
  r.partnum = readStatus(reg::Partnum);
  r.version = readStatus(reg::Version);
  r.answers = r.version != 0x00 && r.version != 0xFF;
  if (!ready || !r.answers || r.partnum != 0x00) return r;
  // The version differs between chip revisions (0x04, 0x14, others on clones).
  // The reset values of SYNC1, SYNC0 and PKTLEN identify the chip instead.
  uint8_t v[3] = {0, 0, 0};
  readRegs(reg::Sync1, v, sizeof(v));
  r.is_cc1101 = v[0] == 0xD3 && v[1] == 0x91 && v[2] == 0xFF;
  if (!r.is_cc1101) return r;
  const uint8_t a[2] = {0x5A, 0xA5}, b[2] = {0xA5, 0x5A};
  writeRegs(reg::Sync1, a, 2);
  readRegs(reg::Sync1, v, 2);
  r.readback_ok = !memcmp(a, v, 2);
  writeRegs(reg::Sync1, b, 2);
  readRegs(reg::Sync1, v, 2);
  r.readback_ok = r.readback_ok && !memcmp(b, v, 2);
  // After a reset GDO0 carries a 135 kHz clock (IOCFG0 = 0x3F). On the
  // interrupt pin it keeps the radio task awake all the time, and the start of
  // the firmware never gets any further (1.0.0-beta.5, GDO0 wired).
  gdoLevel(false);
  return r;
}

bool Chip::waitState(uint8_t want, uint8_t alt, uint32_t timeout_us) {
  const uint32_t t0 = b_.us();
  for (;;) {
    const bool expired = b_.us() - t0 > timeout_us;
    state_ = stableStatus(reg::Marcstate) & 0x1F;
    if (state_ == want || state_ == alt) return true;
    if (expired) return false;
    b_.delayUs(20);
  }
}

#ifdef MS_TEST_CC1101
uint16_t g_override[kImageLen];
#endif

bool Chip::configure(const RfConfig& c) {
  uint8_t image[kImageLen], back[kImageLen], test[3];
  registerImage(c, image);
  image[reg::Fsctrl0] = static_cast<uint8_t>(tracker_.value());
#ifdef MS_TEST_CC1101
  for (size_t i = 0; i < kImageLen; ++i)
    if (g_override[i]) image[i] = static_cast<uint8_t>(g_override[i]);
#endif
  thr_ = 0xFF;
  bool ok = false;
  // Long wires: a write can get lost, so everything is read back.
  for (int i = 0; i < 3 && !ok; ++i) {
    if (!b_.reset()) continue;
    gdoLevel(false);  // stop the clock on GDO0 first, see identify()
    writeRegs(0, image, kImageLen);
    writeRegs(reg::Test2, kTest, sizeof(kTest));
    readRegs(0, back, kImageLen);
    readRegs(reg::Test2, test, sizeof(test));
    ok = !memcmp(image, back, kImageLen) && !memcmp(kTest, test, sizeof(kTest));
  }
  if (!ok) return false;
  fsctrl0_ = static_cast<int8_t>(image[reg::Fsctrl0]);
  cmd(strobe::Scal);
  b_.delayUs(100);  // leave IDLE before waiting for it
  if (!waitState(marc::Idle, marc::Idle, 5000)) return false;
  return readReg(reg::Fscal1) != 0x3F;  // 0x3F = PLL not in lock (errata)
}

bool Chip::idle() {
  cmd(strobe::Sidle);
  return waitState(marc::Idle, marc::RxOverflow, 2000);
}

void Chip::gdoLevel(bool high) {
  writeReg(reg::Iocfg2, high ? kGdoHigh : kGdoLow);
  writeReg(reg::Iocfg0, high ? kGdoHigh : kGdoLow);
}

void Chip::setThreshold(size_t bytes) {
  const uint8_t t = static_cast<uint8_t>(bytes / 4 - 1);
  if (t == thr_) return;
  writeReg(reg::Fifothr, t);
  thr_ = t;
}

bool Chip::startRx() {
  armed_at_ = b_.us();
  // SFRX is only allowed in IDLE or after an overflow.
  if (!idle()) return false;
  cmd(strobe::Sfrx);
  int8_t corr = tracker_.value();
#ifdef MS_TEST_CC1101
  if (g_override[reg::Fsctrl0]) corr = fsctrl0_;  // fixed value for the comparison
#endif
  if (corr != fsctrl0_) {
    writeReg(reg::Fsctrl0, static_cast<uint8_t>(corr));
    fsctrl0_ = corr;
  }
  writeReg(reg::Iocfg2, kGdoRxThreshold);
  writeReg(reg::Iocfg0, kGdoRxThreshold);
  writeReg(reg::Pktctrl0, kLenInfinite);
  thr_ = 0xFF;
  setThreshold(kMinThreshold);
  const uint32_t t0 = b_.us();
  cmd(strobe::Srx);
  if (!waitState(marc::Rx, marc::RxRst, 5000)) return false;  // about 0.8 ms with calibration
  arm_us_ = b_.us() - t0;
  return true;
}

bool Chip::receiving() {
  const uint8_t s = stableStatus(reg::Marcstate) & 0x1F;
  return s == marc::Rx || s == marc::RxEnd || s == marc::RxRst;
}

bool Chip::frameWaiting() {
  const uint8_t n = stableStatus(reg::Rxbytes);
  return (n & kOverflow) || n >= kMinThreshold;
}

bool Chip::refreshIfIdle() {
  const uint32_t age = b_.us() - armed_at_;
  if (age < kRefreshUs) return false;
  const uint8_t st = readStatus(reg::Pktstatus);
  if ((st & 0x08) || stableStatus(reg::Rxbytes) != 0) return false;  // sync word seen, frame arriving
  // Carrier: possibly a preamble. Permanent interference must not block the
  // refresh for ever.
  if ((st & 0x40) && age < 2 * kRefreshUs) return false;
  startRx();  // a failure shows in receiving()
  return true;
}

Read Chip::readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len, int16_t& rssi) {
  len = 0;
  rssi = rssiDbmX2(readStatus(reg::Rssi));  // frozen since the sync word (datasheet 17.3)
  frame_offset_ = fsctrl0_ + static_cast<int8_t>(stableStatus(reg::Freqest));
  if (cap < kFirstBytes) return Read::HeaderInvalid;
  size_t got = 0, total = 0;
  bool fixed = false;
  uint8_t last_n = 0;
  uint32_t progress = b_.us();
  for (;;) {
    const uint8_t raw = stableStatus(reg::Rxbytes);
    const uint8_t n = raw & 0x7F;
    if (n > kFifoMax) return Read::Overrun;
    size_t take = 0;         // bytes to read now
    bool short_wait = false;  // only a few bytes missing: no sleep
    if (total == 0) {
      // Errata "RX FIFO pointer": never empty the FIFO while bytes arrive.
      if (n > kFirstBytes) take = kFirstBytes;
    } else {
      const size_t rest = total - got;
      if (n >= rest) {  // also after an overflow: the FIFO content is valid
        readRegs(reg::Fifo, buf + got, rest);
        len = static_cast<uint16_t>(total);
        return Read::Complete;
      }
      if (raw & kOverflow) return Read::Overrun;
      // Let the chip stop at the end of the frame (datasheet 15.2.2). PKTLEN 0
      // is not allowed; then it keeps receiving until the next startRx().
      if (!fixed && rest < 256 && (total & 0xFF)) {
        writeReg(reg::Pktctrl0, kLenFixed);
        fixed = true;
      }
      if (rest > kTail) {
        setThreshold(kBurst);
        if (n >= kBurst) take = n - 1;
      } else {
        const size_t t = rest & ~static_cast<size_t>(3);
        if (t >= kMinThreshold) setThreshold(t);
        short_wait = n >= t;  // fewer than 4 bytes (80 us each) missing
      }
    }
    if (take) {
      readRegs(reg::Fifo, buf + got, take);
      got += take;
      if (total == 0) {
        total = len_fn(buf, got, ctx);
        if (total <= got || total > cap) return Read::HeaderInvalid;
        writeReg(reg::Pktlen, static_cast<uint8_t>(total));
      }
      last_n = 0;
      progress = b_.us();
      continue;
    }
    if (n != last_n) {
      last_n = n;
      progress = b_.us();
    } else if (b_.us() - progress > (short_wait ? kTailStallUs : kStallUs)) {
      return Read::Timeout;
    }
    if (short_wait) b_.delayUs(40);
    else b_.waitIrq();
  }
}

}  // namespace cc1101
