#pragma once
// CC1101 receiver logic (PLAN_EIGENBAU phase 2). Pure C++ without Arduino: the
// SPI transport is the Bus interface, so the logic is unit tested against a
// simulated chip. Receive only: no TX strobe, TX FIFO or PATABLE access exists.
//
// Sources: TI datasheet SWRS061I, errata SWRZ020E, application note AN067
// (SWRA234, "Wireless MBUS Implementation", register settings radio link B).

#include <stddef.h>
#include <stdint.h>

namespace cc1101 {

namespace reg {
constexpr uint8_t Iocfg2 = 0x00;
constexpr uint8_t Iocfg0 = 0x02;
constexpr uint8_t Fifothr = 0x03;
constexpr uint8_t Sync1 = 0x04;
constexpr uint8_t Pktlen = 0x06;
constexpr uint8_t Pktctrl0 = 0x08;
constexpr uint8_t Fsctrl0 = 0x0C;
constexpr uint8_t Freq2 = 0x0D;
constexpr uint8_t Mdmcfg4 = 0x10;
constexpr uint8_t Fscal1 = 0x25;
constexpr uint8_t Test2 = 0x2C;
// status registers (burst bit set)
constexpr uint8_t Partnum = 0x30;
constexpr uint8_t Version = 0x31;
constexpr uint8_t Freqest = 0x32;
constexpr uint8_t Rssi = 0x34;
constexpr uint8_t Marcstate = 0x35;
constexpr uint8_t Pktstatus = 0x38;
constexpr uint8_t Rxbytes = 0x3B;
constexpr uint8_t Fifo = 0x3F;
}  // namespace reg

namespace strobe {
constexpr uint8_t Sres = 0x30;
constexpr uint8_t Scal = 0x33;
constexpr uint8_t Srx = 0x34;
constexpr uint8_t Sidle = 0x36;
constexpr uint8_t Sfrx = 0x3A;
}  // namespace strobe

namespace hdr {
constexpr uint8_t Read = 0x80;
constexpr uint8_t Burst = 0x40;
}  // namespace hdr

namespace marc {
constexpr uint8_t Idle = 0x01;
constexpr uint8_t Rx = 0x0D;
constexpr uint8_t RxEnd = 0x0E;
constexpr uint8_t RxRst = 0x0F;
constexpr uint8_t RxOverflow = 0x11;
}  // namespace marc

class Bus {
 public:
  // One SPI access: CS low, wait for CHIP_RDYn, header, n data bytes (tx or rx
  // may be nullptr), CS high.
  virtual void access(uint8_t header, const uint8_t* tx, uint8_t* rx, size_t n) = 0;
  // Reset sequence of datasheet 19.1.2 including the waits for CHIP_RDYn.
  // False if the chip never gets ready.
  virtual bool reset() = 0;
  virtual uint32_t us() = 0;
  virtual void delayUs(uint32_t us) = 0;
  virtual void waitIrq() = 0;  // sleep until the interrupt line rises, at most about 2 ms

 protected:
  ~Bus() = default;
};

struct RfConfig {
  uint32_t frequency_hz = 0;
  uint8_t chanbw = 0;  // MDMCFG4[7:4]
  uint8_t sync[2] = {0, 0};
};

constexpr uint32_t kXtalHz = 26000000;
constexpr uint8_t kImageLen = 0x27;  // registers 0x00..0x26
constexpr uint8_t kRegCount = 0x2F;  // configuration registers 0x00..0x2E
void registerImage(const RfConfig& c, uint8_t image[kImageLen]);
uint32_t frequencyWord(uint32_t hz);
uint32_t chanbwHz(uint8_t chanbw);      // double sideband
int16_t rssiDbmX2(uint8_t raw);         // RSSI register -> dBm * 2

// Frequency error of the module (crystal), learned from valid frames. Cheap
// modules can be further off than the chip corrects by itself (a quarter of the
// channel filter). Values in steps of FSCTRL0 and FREQEST, kXtalHz / 2^14.
class OffsetTracker {
 public:
  void add(int steps);  // total offset of a frame with valid CRC
  int8_t value() const { return value_; }

  static constexpr size_t kSamples = 9;     // median of the last frames: senders differ, too
  static constexpr size_t kMinSamples = 3;
  static constexpr int kMinChange = 6;      // about 10 kHz
  static constexpr int kLimit = 100;        // about 160 kHz

 private:
  int16_t v_[kSamples] = {0};
  size_t n_ = 0, pos_ = 0;
  int8_t value_ = 0;
};
constexpr int32_t stepsToHz(int steps) { return static_cast<int32_t>(static_cast<int64_t>(steps) * kXtalHz / 16384); }

enum class Read : uint8_t { Complete, HeaderInvalid, Overrun, Timeout };
using LengthFn = size_t (*)(const uint8_t* first, size_t n, void* ctx);

struct Ident {
  bool answers = false;  // something plausible on MISO
  bool is_cc1101 = false;
  bool readback_ok = false;
  uint8_t partnum = 0xFF, version = 0xFF;
};

#ifdef MS_TEST_CC1101
// Reception tests only (build flag): register values that replace those of the
// profile at the next configure(): 0x100 + value, 0 = unchanged.
extern uint16_t g_override[kImageLen];
#endif

class Chip {
 public:
  explicit Chip(Bus& b) : b_(b) {}

  Ident identify();  // resets the chip
  bool configure(const RfConfig& c);
  bool startRx();
  bool idle();
  bool receiving();
  // Drives both GDO lines to a fixed level (wiring test); configure() or
  // startRx() returns them to their receive function.
  void gdoLevel(bool high);
  // Bytes are waiting for readFrame().
  bool frameWaiting();
  // Receiver has been idle for a while: start it again (fresh calibration, way
  // out of a stuck receiver). Never interrupts a frame. Returns true if done.
  bool refreshIfIdle();
  Read readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len, int16_t& rssi_dbm_x2);

  // Offset of the last frame in steps: applied correction + estimate of the chip.
  int frameOffset() const { return frame_offset_; }
  // A frame with this offset had a valid CRC. A new correction takes effect at
  // the next startRx().
  void learnOffset(int steps) { tracker_.add(steps); }
  int8_t correction() const { return fsctrl0_; }

  uint8_t readReg(uint8_t addr);
  uint8_t readStatus(uint8_t addr);
  void readRegs(uint8_t addr, uint8_t* out, size_t n);
  // Status registers change while they are read (errata "SPI Read
  // Synchronization Issue"): read until two values agree.
  uint8_t stableStatus(uint8_t addr);

  uint32_t lastArmUs() const { return arm_us_; }
  uint8_t lastState() const { return state_; }  // MARCSTATE at the last failed transition

  static constexpr uint32_t kRefreshUs = 10000000;  // refresh after 10 s without a frame start
  static constexpr size_t kFirstBytes = 3;          // passed to LengthFn
  static constexpr size_t kBurst = 16;              // FIFO level that starts a read
  static constexpr size_t kTail = 19;               // last part is read in one go

 private:
  void cmd(uint8_t strobe) { b_.access(strobe, nullptr, nullptr, 0); }
  void writeReg(uint8_t addr, uint8_t v) { b_.access(addr, &v, nullptr, 1); }
  void writeRegs(uint8_t addr, const uint8_t* v, size_t n) { b_.access(addr | hdr::Burst, v, nullptr, n); }
  void setThreshold(size_t bytes);  // 4..64, multiple of 4
  bool waitState(uint8_t want, uint8_t alt, uint32_t timeout_us);

  Bus& b_;
  uint32_t armed_at_ = 0;
  uint32_t arm_us_ = 0;
  uint8_t state_ = 0;
  uint8_t thr_ = 0xFF;
  OffsetTracker tracker_;
  int8_t fsctrl0_ = 0;  // value in the chip
  int frame_offset_ = 0;
};

}  // namespace cc1101
