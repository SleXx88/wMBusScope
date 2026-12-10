#pragma once
// E-mail reports and alerts for the user's own meters.
//
//  * Runs in the Arduino loop task (priority 1, below radio and processor),
//    see loopOnce(); one mail at a time, sent synchronously there. A TLS
//    session needs ~45 KB heap for a few seconds: meanwhile busy() is true and
//    the web server answers 503 instead of risking an out-of-memory abort.
//    The radio and processor tasks never call into this module.
//  * Reports: daily / weekly / monthly at a configured local time, content
//    selectable (readings, consumption since the previous report, daily
//    table from the SD card, reception, system). Consumption is measured
//    against the readings stored with the previous report of the same type
//    (NVS "ms_mails", one write per sent report).
//  * Alerts: meter not received for N hours, meter status flags (battery,
//    error), daily consumption above a limit, no consumption-free hour within
//    24 h (possible leak), SD card problem, unexpected restart. Edge-triggered
//    and repeated at most every `alert_repeat_hours`.
//  * Only whitelisted meters are reported (D10/D12). The SMTP password is
//    write-only; a stored password is only sent to the server it was entered
//    for (same rule as MQTT, D14).

#include <ArduinoJson.h>

namespace mail {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

void begin();
// Called from the Arduino loop task (scheduler every 2 s, sending inline).
void loopOnce();
// A mail is being sent (TLS session open): heavy web requests are refused.
bool busy();

// Redacted configuration, state, recent sends.
void fillStatus(JsonObject o);
// Validate and store (flat fields as returned by fillStatus; "password" empty
// or absent = unchanged, "password_clear": true deletes it).
Result applyConfig(JsonObjectConst in);
// Settings for the configuration backup (D65) in the applyConfig() form; the
// password only with secrets = true (encrypted backup).
void fillBackup(JsonObject o, bool secrets);
// Test mail with the stored configuration merged with `in` (not stored).
uint32_t startTest(JsonObjectConst in, Result& r);
// Send a report now ("daily" | "weekly" | "monthly") as a preview: does not
// change the reference readings of the regular reports.
uint32_t sendNow(const char* report, Result& r);
bool fillJob(uint32_t id, JsonObject o);

// disabled|idle|sending|error
const char* stateString();
// Configuration (for /capabilities): reports enabled, transport with TLS/STARTTLS.
bool enabled();
bool usesTls();

}  // namespace mail
