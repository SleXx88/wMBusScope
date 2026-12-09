#pragma once
// Common receive-only radio driver interface (PLAN_HARDWARE phase 4).
//
// One implementation per transceiver family (SX1276, SX1262, CC1101). The
// radio task is the only caller after boot diagnostics; every method except
// info() runs in the radio task (or in setup() before the task starts).
// No transmit functions exist by design (wMBusScope is RX-only).

#include <stddef.h>
#include <stdint.h>

#include "radio_profiles.h"

namespace radio {

struct ProbeResult {
  bool spi_ok = false;       // plausible response on MISO (not 0x00 / 0xFF)
  uint8_t version = 0;       // chip version / identification register
  bool family_ok = false;    // chip family matches the driver
  bool write_readback_ok = false;
  const char* family = "unknown";
  char ident[17] = {0};      // identification string if the chip has one (SX126x: register 0x0320)
};

// Static facts a driver reports about itself (shown in /capabilities).
struct DriverInfo {
  const char* family;        // "SX1276", "SX1262", "CC1101"
  uint16_t max_frame_bytes;  // longest on-air frame after the sync word the driver can deliver
  bool rssi;                 // RSSI per frame available
  int8_t irq_pin;            // GPIO that signals "data available", -1 = polling only
};

// Result of one radio task wake-up (interrupt or poll timeout).
enum class PollEvent : uint8_t {
  None,             // nothing to do
  FrameStart,       // sync word seen, frame data waiting -> readFrame()
  Overrun,          // receiver lost data -> re-arm
  PreambleRestart,  // preamble without sync word, demodulator restarted
};

enum class ReadResult : uint8_t {
  Complete,       // len bytes in buf
  HeaderInvalid,  // first bytes do not start a known frame
  Overrun,        // FIFO/buffer overrun while reading
  Timeout,        // no progress while reading
};

// Called by the driver with the first `n` bytes after the sync word; returns
// the total on-air length or 0 if the start is not a valid frame. `ctx` is
// passed through unchanged (the radio task stores mode/format there).
using LengthFn = size_t (*)(const uint8_t* first, size_t n, void* ctx);
constexpr size_t kLengthBytes = 3;  // bytes LengthFn needs

// Register snapshot for diagnostics; layout is driver specific.
struct RegSnapshot {
  bool alive = false;       // identification register still reads the expected value
  int16_t mode = -1;        // raw operating mode, -1 if unknown
  uint16_t len = 0;         // bytes used in data[]
  uint8_t data[72] = {0};
};

// Chip state captured at the last failed RX arm (diagnostics).
struct ArmFailure {
  uint8_t reason = 0;  // 0 none, 1 no PLL lock, 2 unexpected mode
  uint8_t status = 0;  // driver specific status/IRQ register
  uint8_t mode = 0;    // driver specific mode register
};

// Wiring test of self-built hardware: makes the chip toggle its lines.
enum class WiringResult : uint8_t {
  Ok,             // every connected line works (a missing optional line is fine)
  ResetNoEffect,
  BusyNoSignal,
  IrqNoSignal,
  ChipSetup,      // receiver setup failed
};

// Level check that a floating pin cannot pass: the internal pull resistor (if
// the pin has one) works against the expected level.
bool lineIs(int8_t pin, bool high);

class Driver {
 public:
  virtual const DriverInfo& info() const = 0;

  // Reset and identify the chip (setup(), before the radio task starts).
  virtual ProbeResult probe() = 0;
  // After a successful probe(), before the radio task starts. Leaves the chip
  // in standby; receive only like everything else.
  virtual WiringResult testWiring(const ProfileParams& p) = 0;
  // Whether this driver can receive the profile (modes, bitrate, frame length).
  virtual bool supports(const ProfileParams& p) const = 0;
  // Single sideband RX and AFC bandwidth the chip uses for the profile, 0 = none.
  virtual void bandwidths(const ProfileParams& p, uint32_t& rx_hz, uint32_t& afc_hz) const = 0;

  // ---- radio task only ----
  virtual bool configure(const ProfileParams& p) = 0;  // standby + FSK setup, readback checked
  virtual bool startRx() = 0;                          // clear buffers and enter RX
  virtual void standby() = 0;
  virtual bool isReceiving() = 0;                      // chip is in a receive mode
  virtual PollEvent poll() = 0;
  // Read one frame after PollEvent::FrameStart. Does not re-arm the receiver.
  // May block in ulTaskNotifyTake() for the rest of the frame.
  virtual ReadResult readFrame(uint8_t* buf, size_t cap, LengthFn len_fn, void* ctx, uint16_t& len,
                               int16_t& rssi_dbm_x2) = 0;
  virtual void snapshot(RegSnapshot& out) = 0;
  virtual uint32_t lastArmUs() const = 0;  // RX command -> receiver ready
  virtual ArmFailure lastArmFailure() const = 0;
  // Carrier offset of the last frame (SX1276: AFC correction, also after
  // PreambleRestart; CC1101: own estimate). False if the chip has no such value
  // (SX1262).
  virtual bool freqOffsetHz(int32_t& hz) const { (void)hz; return false; }
  // A frame with this offset had a valid CRC: lets the driver correct the
  // frequency error of the module.
  virtual void learnOffset(int32_t hz) { (void)hz; }

 protected:
  ~Driver() = default;  // drivers are static objects, never deleted through the interface
};

// The driver for the board profile. Self-built hardware: first call only after
// board::customBegin().
Driver& boardDriver();

}  // namespace radio
