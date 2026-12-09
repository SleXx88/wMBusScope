#pragma once
// Radio task: exclusive owner of the transceiver (radio::Driver) while scanning.
//
//   IRQ pin ISR --notify--> radio task --queue--> processor task
//
// The ISR only timestamps and notifies. The radio task lets the driver read
// the frame (length from the first bytes after the sync word), re-arms the
// receiver immediately and hands the raw bytes to the processor via a bounded
// queue (drops are counted). All configuration changes arrive through a
// command queue and are applied between frames.

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "radio/radio_profiles.h"
#include "radio/driver.h"
#include "rx_types.h"

namespace scanner {

enum class RadioState : uint8_t { Stopped, Scanning, Reconfiguring, Error };
const char* toString(RadioState s);

struct RadioStatus {
  RadioState state;
  const radio::ProfileParams* profile;
  uint32_t scan_started_ms;     // uptime when current scan started (0 if stopped)
  uint32_t scan_total_ms;       // accumulated scan time this boot
  uint32_t gaps;                // number of intentional receive interruptions
  uint32_t gap_total_ms;        // their accumulated duration
  uint32_t last_gap_reason_ms;  // uptime of last gap
  const char* last_gap_reason;
  const char* last_error;
};

// Start the radio task. `radio` must already be probed successfully.
bool startRadioTask(radio::Driver* radio, QueueHandle_t out_queue);

// Commands (thread safe, non-blocking enqueue). Return false if the command
// queue is full or the argument is invalid. `wait_ms` > 0 waits until the
// radio task has applied the command.
bool requestStart(uint32_t wait_ms = 300);
bool requestStop(uint32_t wait_ms = 300);
bool requestProfile(const radio::ProfileParams* p, uint32_t wait_ms = 500);

RadioStatus radioStatus();

// Interruption caused outside the radio task (firmware update), counted with
// the other receive gaps.
void noteGap(const char* reason, uint32_t dur_ms);

// Processor: carrier offset of a frame with valid CRC, passed on to the driver.
void noteValidOffset(int32_t hz);

// Register snapshot taken inside the radio task (diagnostics only).
struct RegDump {
  bool valid;
  uint32_t uptime_ms;
  radio::RegSnapshot snap;  // layout depends on the driver (see its snapshot())
};
bool requestRegDump(RegDump& out, uint32_t wait_ms = 300);
radio::ArmFailure lastArmFailure();  // chip state when RX could not be armed even after the retry
uint32_t radioTaskStackFree();

}  // namespace scanner
