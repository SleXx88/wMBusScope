#pragma once
// SX1262 (SX126x) GFSK receiver, receive only (PLAN_HARDWARE phase 4, step b).
//
// Command and register values: Semtech SX1261/2 datasheet, cross-checked with
// jgromes/RadioLib SX126x_commands.h / SX126x_registers.h. Receive setup and
// the long packet read follow the tested wM-Bus receiver
// SzczepanLeon/esphome-components components/wmbus_radio/transceiver_sx1262
// (Semtech AN1200.53): the packet engine runs in fixed length mode and the
// payload length register is kept just behind the write pointer while the
// frame is streamed out of the 256-byte circular buffer, so frames longer
// than 255 bytes (T1 after 3-of-6) are received completely.
//
// RF front-end pins are not handled here (board/frontend.cpp); DIO2 switches
// the RX/TX path if the board profile says so. No transmit command is ever sent.

#include <Arduino.h>
#include <SPI.h>

#include "board_profile.h"
#include "driver.h"
#include "radio_profiles.h"
#include "spi_bus.h"

namespace radio {

class Sx1262 final : public Driver {
 public:
  explicit Sx1262(const board::Profile& p);

  const DriverInfo& info() const override { return info_; }
  ProbeResult probe() override;
  WiringResult testWiring(const ProfileParams& p) override;
  bool supports(const ProfileParams& p) const override;
  void bandwidths(const ProfileParams& p, uint32_t& rx_hz, uint32_t& afc_hz) const override;

  bool configure(const ProfileParams& p) override;
  bool startRx() override;
  void standby() override;
  bool isReceiving() override;
  PollEvent poll() override;
  ReadResult readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                       int16_t& rssi_dbm_x2) override;
  // data[0] status, [1..2] IRQ status, [3..4] device errors, [5..7] packet status
  // (RxStatus, RssiSync, RssiAvg), [8] RX address pointer, [9] payload length,
  // [10] RX gain, [11..18] sync word, [19..34] version string
  void snapshot(RegSnapshot& out) override;
  uint32_t lastArmUs() const override { return last_arm_us_; }
  ArmFailure lastArmFailure() const override { return arm_fail_; }

  uint16_t lastDeviceErrors() const { return last_errors_; }

 private:
  void begin();
  void hardReset();
  bool waitBusy(uint32_t timeout_us);
  // Command with argument bytes; false if BUSY did not drop in time.
  bool cmd(uint8_t op, const uint8_t* args = nullptr, size_t n = 0);
  bool cmd1(uint8_t op, uint8_t a) { return cmd(op, &a, 1); }
  // Read command: opcode, prefix bytes, one NOP (returns status), then n data bytes.
  bool readCmd(uint8_t op, const uint8_t* prefix, size_t np, uint8_t* out, size_t n, uint8_t* status = nullptr);
  bool writeRegs(uint16_t addr, const uint8_t* data, size_t n);
  bool readRegs(uint16_t addr, uint8_t* data, size_t n);
  uint8_t readReg(uint16_t addr);
  bool writeReg(uint16_t addr, uint8_t v) { return writeRegs(addr, &v, 1); }
  bool readBuffer(uint8_t offset, uint8_t* data, size_t n);
  uint8_t status();
  uint16_t irqStatus();
  uint16_t deviceErrors();

  const board::Profile& p_;
  DriverInfo info_;
  SPIClass spi_;
  SPISettings settings_{8000000, MSBFIRST, SPI_MODE0};
  bool begun_ = false;
  uint32_t byte_us_ = 80;  // air time of one byte at the configured chip rate
  uint32_t last_arm_us_ = 0;
  uint16_t last_errors_ = 0;
  ArmFailure arm_fail_;
};

}  // namespace radio
