#pragma once
// MQTT publisher and Home Assistant discovery for the user's own meters.
//
//  * Runs in its own low-priority task on core 0. The radio and processor
//    tasks never call into this module; it polls the meter snapshot and the
//    telegram ring (copy-out under short locks) about once per second.
//  * Only whitelisted meters are published. The device list of foreign
//    devices (discovery.*) is never sent (user decision D10/D12).
//  * Reconnect with exponential backoff (5 s .. 60 s), LWT "offline"
//    (retained) on <base>/status, retained state and discovery topics.
//  * The broker password is write-only: never returned by the API, never
//    logged. Changing broker host, port or user requires re-entering it, so a
//    stored password can't be redirected to another server (D14).

#include <ArduinoJson.h>

namespace mqtt {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

// Load configuration from NVS and start the task. Call after net::begin().
void begin();

// Redacted configuration and live state.
void fillStatus(JsonObject o);

// Validate and store a configuration change (fields as in fillStatus;
// "password" empty/absent = unchanged, "password_clear": true = delete).
Result applyConfig(JsonObjectConst in);
// Settings for the configuration backup (D65) in the applyConfig() form; the
// password only with secrets = true (encrypted backup).
void fillBackup(JsonObject o, bool secrets);

// Test a candidate configuration (same fields, not stored) as an
// asynchronous job. Returns the job id (0 on error, see r).
uint32_t startTest(JsonObjectConst in, Result& r);
bool fillTestJob(uint32_t id, JsonObject o);

// Short state for status/OLED: disabled|waiting_network|connecting|connected|error
const char* stateString();
bool isConnected();
// Configuration switches (for /capabilities).
bool enabled();
bool discoveryEnabled();
// Enabled but not connected for this long (0 = connected or disabled).
uint32_t disconnectedForMs();

}  // namespace mqtt
