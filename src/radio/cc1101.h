#pragma once
// CC1101 driver (self-built hardware only). The receiver logic is in
// lib/cc1101; this file connects it to SPI, GPIO and the radio task.
// Ownership as for the other drivers: radio task only after boot diagnostics.

#include <Arduino.h>
#include <SPI.h>

#include "board_profile.h"
#include "cc1101_core.h"
#include "driver.h"

namespace radio {

#ifdef MS_TEST_CC1101
// Reception tests only: RSSI while waiting, sampled at every poll (<= 5 ms), and
// the moments with a signal. Written by the radio task, read without a lock.
struct Cc1101Test {
  static constexpr size_t kEvents = 64;
  uint32_t samples = 0, hist[14] = {0};  // 10 dB bins from -120 dBm
  uint32_t events = 0;                   // signal above the threshold (start of each)
  struct Ev { uint32_t ms; int16_t rssi_x2; int8_t freqest; uint8_t pktstatus; } ev[kEvents];
  // Where the errors of a frame are: bit i = block i (C1: CRC block, T1: 24
  // symbols) is bad. No content and no address. Written by the processor task.
  uint32_t frames = 0;
  struct Fr { uint32_t ms, bad; int16_t rssi_x2, offset_khz; uint16_t len; uint8_t mode, blocks; } fr[kEvents];
};
extern Cc1101Test g_cc1101_test;
#endif

class Cc1101 final : public Driver, private cc1101::Bus {
 public:
  explicit Cc1101(const board::Profile& p);

  const DriverInfo& info() const override { return info_; }
  ProbeResult probe() override;
  WiringResult testWiring(const ProfileParams& p) override;
  bool supports(const ProfileParams& p) const override;
  void bandwidths(const ProfileParams& p, uint32_t& rx_hz, uint32_t& afc_hz) const override;

  bool configure(const ProfileParams& p) override;
  bool startRx() override;
  void standby() override { chip_.idle(); }
  bool isReceiving() override { return chip_.receiving(); }
  PollEvent poll() override;
  ReadResult readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                       int16_t& rssi_dbm_x2) override;
  // data[0x00..0x2E] = configuration registers, data[0x2F..0x3C] = status
  // registers 0x30..0x3D
  void snapshot(RegSnapshot& out) override;
  uint32_t lastArmUs() const override { return chip_.lastArmUs(); }
  ArmFailure lastArmFailure() const override { return arm_fail_; }
  bool freqOffsetHz(int32_t& hz) const override {
    hz = cc1101::stepsToHz(chip_.frameOffset());
    return true;
  }
  void learnOffset(int32_t hz) override;

 private:
  void begin();
  bool waitReady(uint32_t timeout_us);  // CS is low: MISO (SO) shows CHIP_RDYn
  // cc1101::Bus
  void access(uint8_t header, const uint8_t* tx, uint8_t* rx, size_t n) override;
  bool reset() override;
  uint32_t us() override { return micros(); }
  void delayUs(uint32_t us) override { delayMicroseconds(us); }
  void waitIrq() override;

  const board::Profile& p_;
  DriverInfo info_;
  SPIClass spi_;
  // Burst access allows 6.5 MHz (datasheet table 22); less for free wiring.
  SPISettings settings_{4000000, MSBFIRST, SPI_MODE0};
  cc1101::Chip chip_;
  bool begun_ = false;
  uint8_t version_ = 0;
  ArmFailure arm_fail_;
};

}  // namespace radio
