#pragma once
// Newline-delimited JSON protocol on the USB serial port.
//
// Request : {"id":"<client id>","cmd":"<command>", "args":{...}}
// Response: {"t":"resp","id":"<same id>","ok":true,"data":{...}}
//           {"t":"resp","id":"<same id>","ok":false,"error":{"code":"...","message":"..."}}
// Log     : {"t":"log","lvl":"info|warn|error","ts_ms":<uptime>,"msg":"..."}
// Event   : {"t":"evt","type":"...","boot_id":"...","data":{...}}
//
// The same port understands Improv Serial packets ("IMPROV..."), the WLAN setup
// of installer pages in the browser (improv_serial.h).
//
// Every protocol line starts with '{'. Anything else on the port (ROM
// bootloader output, panics) is not protocol and must be ignored by clients.

#include <Arduino.h>
#include <ArduinoJson.h>

namespace api {

void serialBegin();
// Thread-safe emit of a complete JSON line. Drops (and counts) the line if the
// serial mutex cannot be taken within a short timeout – never blocks long.
bool serialEmit(const JsonDocument& doc);
// Binary packet, followed by a line feed so that line readers stay in step.
bool serialWriteRaw(const uint8_t* data, size_t n);
void serialLog(const char* level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
uint32_t serialDroppedLines();

// Starts the serial command task (low priority).
void startSerialTask();

}  // namespace api
