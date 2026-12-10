#pragma once
#include <time.h>
// Network manager: WLAN STA / AP / AP+STA with transactional configuration.
//
//  * The radio never waits for the network. All WiFi calls run in the
//    low-priority "net" task on core 0.
//  * A configuration change is a candidate: validated, stored with a
//    "pending" flag, tested asynchronously, and must be confirmed within the
//    confirm window. Otherwise, or after a reset while pending, the
//    last-known-good configuration is restored.
//  * Network reset only touches the network namespace, never meters/radio.
//  * Self-built hardware has no display that could show an AP password: until
//    the first setup is finished its AP is open (D51), for one client, for
//    15 minutes, and the web server only offers the WLAN setup there.

#include <ArduinoJson.h>

namespace net {

enum class ApMode : uint8_t { Fallback = 0, Always = 1, Off = 2 };

struct NetConfig {
  uint8_t version;
  bool sta_enabled;
  char sta_ssid[33];
  char sta_pass[64];   // WPA2 passphrase (8..63) or empty
  bool dhcp;
  uint32_t ip, mask, gw, dns1, dns2;  // host order, static only
  char hostname[33];
  ApMode ap_mode;
  char ap_ssid[33];
  char ap_pass[64];    // empty -> generated device AP password
  uint8_t ap_channel;  // 1..13
  bool mdns;
  char ntp_server[64];
  char timezone[48];   // POSIX TZ string, for UI display only
  uint16_t confirm_timeout_s;
};

struct Result {
  const char* code = nullptr;   // nullptr = ok
  char message[96] = {0};
};

// Load config (rolling back an unconfirmed candidate) and start the task.
// `on_stack_ready` runs once in the net task after the WiFi/TCP-IP stack is
// initialised (servers must not be started before that).
void begin(void (*on_stack_ready)());
bool ready();  // the task runs: changes and scans are possible
void hostname(char* out, size_t n);

// Fill JSON with actual state, saved (redacted) configuration and transaction.
void fillStatus(JsonObject o);

// Validate and apply a candidate (merged into the active configuration).
// auto_confirm: keep it as soon as the station is connected, without
// confirm(). For requests over USB; the first setup always works this way.
Result applyCandidate(JsonObjectConst in, bool auto_confirm = false);
Result confirm();
Result rollback();
Result resetNetwork();  // back to factory network settings (setup AP)

// Settings for the configuration backup (D65), in the form applyCandidate()
// takes, plus "roaming" and "password_set". The WLAN passwords (station and
// own AP password) only with secrets = true (encrypted backup).
void fillBackup(JsonObject o, bool secrets);

// Move to a better access point of the same network while connected (mesh,
// repeaters; D60). Off by default, stored on its own (not part of NetConfig, no
// transaction: it never changes how the device connects in the first place).
Result setRoaming(bool on);
bool roaming();
// Search now (roaming must be on and the station connected). Asynchronous; the
// outcome shows in fillStatus() "roaming".
Result roamingCheck();

// Open setup WLAN (self-built hardware only, see above).
bool setupOpenWlan();      // the AP runs without a password now
bool setupRequired();      // first setup not finished
// Request that came in over the open setup WLAN (addresses in network order).
bool viaSetupWlan(uint32_t remote, uint32_t local);
uint32_t apAddress();      // network order

// Asynchronous WLAN scan as a job. Returns job id (>0) or 0 if busy.
uint32_t startScan();
// Returns false if the job id is unknown.
bool fillScanJob(uint32_t id, JsonObject o);

bool timeSynced();
// Network change transaction: none|testing|awaiting_confirmation|... (for /status)
const char* transactionState();
// Result of a change started with auto_confirm.
enum class ChangeState : uint8_t { Running, Connected, Failed };
ChangeState changeState();
// Local time using the configured POSIX time zone (false if not synced).
// Thread-safe: conversions are serialised (the process TZ is global).
bool localTime(struct tm& out);
// Conversion of a given UTC time to local time / local broken-down time to
// UTC with the configured time zone (independent of the NTP state).
bool localTimeAt(time_t t, struct tm& out);
time_t localMakeTime(struct tm& tmv);
// UTC unix time in ms for a given uptime, or -1 if time is not synced.
int64_t utcMsForUptime(uint32_t uptime_ms);
bool staConnected();
// A home WLAN (station) is configured and switched on.
bool staWanted();
bool apActive();
// First setup (device AP with the generated password or open, no home WLAN
// configured): AP name and address for the OLED setup screens. false otherwise.
bool setupInfo(char* ssid, size_t n_ssid, char* ip, size_t n_ip, bool& open);
// Short status for the OLED: e.g. "192.168.178.50" / "AP wMBusScope-1A2B".
void shortStatus(char* line1, size_t n1, char* line2, size_t n2, bool& show_ap_password);

}  // namespace net
