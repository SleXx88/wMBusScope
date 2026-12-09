#pragma once
// Firmware update over the network (D58).
//
// The new image (firmware with the web interface inside) is streamed into the
// unused app slot while the radio is stopped (maintenance state). It must be
// an app image for this chip with the wMBusScope image descriptor of the same
// board; ESP-IDF checks length, checksum and SHA-256 at the end. Only then the
// boot slot is switched and the device restarts. The new firmware stays
// "pending" until it has run for kConfirmAfterMs with a working radio; a crash
// or reset before that makes the bootloader start the previous firmware again.
// No signature check: anyone allowed to restart the device may update it.

#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

namespace ota {

struct Result {
  const char* code = nullptr;  // nullptr = ok, otherwise an API error code
  const char* message = nullptr;
};

constexpr uint32_t kConfirmAfterMs = 60000;   // new firmware counts as good after this uptime
constexpr uint32_t kStallTimeoutMs = 20000;   // upload without data: abort

// Boot: notes whether this firmware still has to prove itself (call early,
// after the radio probe).
void begin();
// Loop task: confirms or rolls back a new firmware, aborts a stalled upload.
void loopOnce(uint32_t now_ms);

// Upload, called from the web server task. `owner` identifies the request; a
// second upload while one runs is refused. write() is called with the data
// in order, finish() after the last byte.
Result start(const void* owner, size_t content_length);
Result write(const void* owner, const uint8_t* data, size_t len);
Result finish(const void* owner);
void abort(const void* owner, const char* why);

bool busy();          // receiving or verifying (radio stopped)
bool restarting();    // done, restart pending
int percent();        // -1 if unknown
const char* lastError();
// Version in the descriptor of the image being received ("" if not seen yet).
const char* newVersion();
// The last update to `version` was rolled back (it did not start properly).
bool rolledBack(const char* version);

// GET /api/v1/system/update
void fill(JsonObject o);
// Image descriptor of the running firmware.
const char* boardId();

}  // namespace ota
