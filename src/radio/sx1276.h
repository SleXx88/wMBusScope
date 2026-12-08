#pragma once
// Minimal register-level SX1276 access (receive only).
// Ownership: after boot diagnostics, only the radio task may call into this
// class. No transmit functions exist by design (wMBusScope is RX-only).

#include <Arduino.h>
#include <SPI.h>

#include "board_profile.h"
#include "driver.h"
#include "spi_bus.h"
#include "radio_profiles.h"

namespace radio {

namespace reg {
constexpr uint8_t Fifo = 0x00;
constexpr uint8_t OpMode = 0x01;
constexpr uint8_t FrfMsb = 0x06;
constexpr uint8_t FrfMid = 0x07;
constexpr uint8_t FrfLsb = 0x08;
constexpr uint8_t BitrateMsb = 0x02;
constexpr uint8_t BitrateLsb = 0x03;
constexpr uint8_t FdevMsb = 0x04;
constexpr uint8_t FdevLsb = 0x05;
constexpr uint8_t Lna = 0x0C;
constexpr uint8_t RxConfig = 0x0D;
constexpr uint8_t RssiConfig = 0x0E;
constexpr uint8_t RssiValue = 0x11;
constexpr uint8_t RxBw = 0x12;
constexpr uint8_t AfcBw = 0x13;
constexpr uint8_t AfcFei = 0x1A;
constexpr uint8_t AfcMsb = 0x1B;
constexpr uint8_t PreambleDetect = 0x1F;
constexpr uint8_t SyncConfig = 0x27;
constexpr uint8_t SyncValue1 = 0x28;
constexpr uint8_t PacketConfig1 = 0x30;
constexpr uint8_t PacketConfig2 = 0x31;
constexpr uint8_t PayloadLength = 0x32;
constexpr uint8_t FifoThresh = 0x35;
constexpr uint8_t ImageCal = 0x3B;
constexpr uint8_t IrqFlags1 = 0x3E;
constexpr uint8_t IrqFlags2 = 0x3F;
constexpr uint8_t DioMapping1 = 0x40;
constexpr uint8_t Version = 0x42;
constexpr uint8_t Tcxo = 0x4B;
constexpr uint8_t BitrateFrac = 0x5D;
}  // namespace reg

namespace flag1 {
constexpr uint8_t ModeReady = 0x80;
constexpr uint8_t RxReady = 0x40;
constexpr uint8_t PllLock = 0x10;
constexpr uint8_t PreambleDetect = 0x02;
constexpr uint8_t SyncAddressMatch = 0x01;
}  // namespace flag1
namespace flag2 {
constexpr uint8_t FifoFull = 0x80;
constexpr uint8_t FifoEmpty = 0x40;
constexpr uint8_t FifoLevel = 0x20;
constexpr uint8_t FifoOverrun = 0x10;
}  // namespace flag2

namespace afcfei {
constexpr uint8_t AfcClear = 0x02;        // write 1: clear RegAfc now
constexpr uint8_t AfcAutoClearOn = 0x01;  // clear RegAfc at the start of every AFC
}  // namespace afcfei

namespace opmode {  // FSK, high frequency port (LowFrequencyModeOn = 0)
constexpr uint8_t Sleep = 0x00;
constexpr uint8_t Standby = 0x01;
constexpr uint8_t FsRx = 0x04;
constexpr uint8_t Rx = 0x05;
}  // namespace opmode

// SX1276 FSK receiver. The 64-byte FIFO is drained in bursts while the frame
// is still on air (DIO1 = FifoLevel), so frames of any wM-Bus length fit.
class Sx1276 final : public Driver {
 public:
  explicit Sx1276(const board::Profile& p);

  const DriverInfo& info() const override { return info_; }
  ProbeResult probe() override;
  WiringResult testWiring(const ProfileParams& p) override;
  bool supports(const ProfileParams& p) const override;
  void bandwidths(const ProfileParams& p, uint32_t& rx_hz, uint32_t& afc_hz) const override {
    rx_hz = rxBwHz(p.reg_rxbw);
    afc_hz = rxBwHz(p.reg_afcbw);
  }

  // FSK receive configuration (radio task only). Returns false if the chip
  // does not reach the requested mode or registers do not read back.
  bool configure(const ProfileParams& prof) override;
  bool startRx() override;    // clear FIFO, FIFO threshold default, enter RX
  void standby() override;
  bool isReceiving() override;  // OpMode is FSRX or RX
  PollEvent poll() override;
  ReadResult readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                       int16_t& rssi_dbm_x2) override;
  // data[0x00..0x43] = registers (FIFO not read, 0), data[0x44] = RegBitrateFrac (0x5D)
  void snapshot(RegSnapshot& out) override;
  uint32_t lastArmUs() const override { return last_arm_us_; }  // RX command -> PLL lock
  ArmFailure lastArmFailure() const override { return arm_fail_; }
  bool freqOffsetHz(int32_t& hz) const override {
    hz = afc_hz_;
    return true;
  }

  static constexpr uint8_t kDefaultFifoThresh = 15;  // FifoLevel => >= 16 bytes
  static constexpr uint8_t kVersion = 0x12;          // RegVersion of SX1276/77/78/79

 private:
  void begin();
  void hardReset();
  void restartRx();  // restart demodulator (new AGC/AFC), keep RX
  void clearAfc();
  void latchAfc();   // RegAfc -> afc_hz_
  void setFifoThreshold(uint8_t t);
  uint8_t irqFlags1() { return readReg(reg::IrqFlags1); }
  uint8_t irqFlags2() { return readReg(reg::IrqFlags2); }
  int16_t rssiDbmX2();  // -RegRssiValue (units of 0.5 dBm, negative)
  bool waitFlag1(uint8_t mask, uint32_t timeout_ms);
  uint8_t readReg(uint8_t addr);
  void writeReg(uint8_t addr, uint8_t value);
  void readBurst(uint8_t addr, uint8_t* buf, size_t len);

  const board::Profile& p_;
  DriverInfo info_;
  SPIClass spi_;
  SPISettings settings_{8000000, MSBFIRST, SPI_MODE0};
  bool begun_ = false;
  bool preamble_pending_ = false;
  uint32_t last_arm_us_ = 0;
  int32_t afc_hz_ = 0;
#ifdef MS_TEST_AFC_HOLD
  bool afc_hold_ = false;  // A/B test: keep RegAfc like the firmware up to 1.0.0-beta.5
#endif
  ArmFailure arm_fail_;
};

}  // namespace radio
