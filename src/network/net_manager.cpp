#include "net_manager.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <lwip/ip_addr.h>
#include <ping/ping_sock.h>
#include <esp_timer.h>
#include <time.h>

#include "api/serial_api.h"
#include "core/auth.h"
#include "core/lazy_mutex.h"
#include "network/captive_dns.h"
#include "netutil.h"
#include "wmbus_crypto.h"

namespace net {

namespace {

constexpr uint8_t kVersion = 1;
constexpr uint32_t kConnectTimeoutMs = 30000;
constexpr uint32_t kFallbackApAfterMs = 60000;
constexpr uint32_t kFallbackApIdleStopMs = 120000;
constexpr size_t kMaxScan = 30;  // mesh networks: several entries per name
// ---- open setup WLAN of self-built hardware (D51)
#ifdef MS_BOARD_CUSTOM
constexpr bool kOpenSetup = true;
#else
constexpr bool kOpenSetup = false;
#endif
constexpr uint32_t kSetupWlanMs = 15UL * 60UL * 1000UL;  // then off until the next power-on
// After the setup the AP stays for a moment so that the phone can show the new
// address (the AP moves to the channel of the home WLAN, phones drop out).
constexpr uint32_t kSetupCloseStaMs = 60000;
constexpr uint32_t kSetupCloseIdleMs = 15000;  // nobody connected any more
constexpr uint32_t kSetupCloseApMs = 8000;     // no home WLAN: AP restarts with the password
constexpr uint32_t kAutoConfirmTimeoutMs = 25000;  // installer pages wait 30 s
const IPAddress kApIpDefault(192, 168, 4, 1);
const IPAddress kApIpAlt(192, 168, 71, 1);
const IPAddress kApMask(255, 255, 255, 0);

enum class StaState : uint8_t { Disabled, Connecting, Connected, Waiting };
const char* toString(StaState s) {
  switch (s) {
    case StaState::Disabled: return "disabled";
    case StaState::Connecting: return "connecting";
    case StaState::Connected: return "connected";
    case StaState::Waiting: return "waiting_retry";
  }
  return "unknown";
}

enum class Txn : uint8_t { None, Testing, AwaitConfirm };
const char* toString(Txn t) {
  switch (t) {
    case Txn::None: return "none";
    case Txn::Testing: return "testing";
    case Txn::AwaitConfirm: return "awaiting_confirmation";
  }
  return "unknown";
}

const char* toString(ApMode m) {
  switch (m) {
    case ApMode::Fallback: return "fallback";
    case ApMode::Always: return "always";
    case ApMode::Off: return "off";
  }
  return "fallback";
}

enum class Req : uint8_t { None, Apply, Confirm, Rollback, Reset, Scan };

struct ScanEntry {
  char ssid[33];
  uint8_t bssid[6];
  int8_t rssi;
  uint8_t channel;
  uint8_t enc;
};

SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(core::lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

// --- state (protected by g_mux) ---
NetConfig g_active{};     // last known good (persisted "active")
NetConfig g_prev{};       // previous good (persisted "prev")
bool g_have_prev = false;
NetConfig g_cand{};       // candidate under test
NetConfig g_running{};    // what the radio is currently configured with
Txn g_txn = Txn::None;
uint32_t g_txn_deadline = 0;
bool g_txn_applied = false;       // the task has switched to the candidate
bool g_auto_confirm = false;
ChangeState g_change = ChangeState::Failed;
char g_last_result[64] = "none";
uint8_t g_fail_reason = 0;  // wifi_err_reason_t of the last failed candidate test
volatile Req g_req = Req::None;

StaState g_sta = StaState::Disabled;
uint32_t g_sta_since = 0;       // when current sta state began
uint32_t g_sta_retry_at = 0;
uint32_t g_backoff_ms = 5000;
uint32_t g_reconnects = 0;
uint8_t g_quick_retries = 0;  // fast retries after an explicit disconnect while connecting
uint32_t g_connected_since = 0;
bool g_ap_on = false;
bool g_ap_is_fallback = false;
IPAddress g_ap_ip = kApIpDefault;
uint32_t g_ap_idle_since = 0;
volatile bool g_setup_open = false;     // first setup not finished (kOpenSetup only)
volatile bool g_ap_open = false;        // the AP has no password: restricts the web server
bool g_setup_expired = false;
uint32_t g_setup_since = 0;
uint32_t g_setup_done_at = 0;           // != 0: finished, the open AP is about to close
bool g_ntp_started = false;
bool g_mdns_started = false;
volatile bool g_disconnect_event = false;
void (*g_on_ready)() = nullptr;
volatile bool g_ready = false;

uint32_t g_scan_job = 0;
bool g_scan_running = false;
bool g_scan_started = false;  // scanNetworks() accepted; only then poll scanComplete()
uint32_t g_scan_since = 0;    // request time; start attempts are retried until kScanStartWindowMs
uint32_t g_scan_retry_at = 0;
uint32_t g_scan_started_at = 0;
constexpr uint32_t kScanStartWindowMs = 10000;
// Own limit instead of the Arduino one (20 x max_ms_per_chan = 6 s): with the
// AP active the driver returns to the AP channel between scan channels and a
// scan took longer than 6 s in about one of three runs, in some runs always
// (Heltec V4, 2026-12-03) -> "Suche fehlgeschlagen" although the scan was
// still running.
constexpr uint32_t kScanTimeoutMs = 15000;
// Shorter dwell per channel than the Arduino default (300 ms): less time away
// from the AP channel for a phone connected to the setup AP. A probe response
// arrives within a few ms; beacons every ~100 ms.
constexpr uint32_t kScanMsPerChannel = 150;
bool g_scan_done = false;
int g_scan_count = 0;
ScanEntry g_scan[kMaxScan];

// ---- change to a better access point of the same network (roaming, D60) -------
// Mesh networks and repeaters send one name from several access points. Once
// connected, the station stays on its access point even when it is far away
// (issue 5). Opt-in, because steering of the mesh system and a switching client
// can work against each other: while the smoothed signal stays below
// kRoamWeakDbm for kRoamWeakForMs, the access points of the own network are
// searched (only that name, at most every kRoamIntervalMs) and the station moves
// to one that is at least kRoamMarginDb stronger. The move is an ordinary
// reconnect to that BSSID; any later reconnect picks the strongest again.
constexpr int kRoamWeakDbm = -75;
constexpr uint32_t kRoamWeakForMs = 5UL * 60UL * 1000UL;
constexpr uint32_t kRoamIntervalMs = 30UL * 60UL * 1000UL;
constexpr int kRoamMarginDb = 10;
constexpr uint32_t kRoamSampleMs = 5000;
constexpr uint32_t kRoamScanMsPerChannel = 120;
// Like Tasmota (SetOption57) and ESPHome (post_connect_roaming): 10 dB margin.
// Moves interrupt MQTT and the web connection for a few seconds, hence a cap
// per day, and an access point that was not reached is skipped for an hour.
constexpr uint8_t kRoamMaxPerDay = 4;
constexpr uint32_t kRoamBlockMs = 60UL * 60UL * 1000UL;
volatile bool g_roam_enabled = false;
volatile bool g_roam_check_req = false;  // POST /network/roaming/check
bool g_roam_scanning = false;
uint32_t g_roam_scan_at = 0;
uint32_t g_roam_last_check = 0;    // uptime of the last search, 0 = none
uint32_t g_roam_weak_since = 0;
int g_roam_rssi_x4 = 0;
bool g_roam_rssi_valid = false;
uint32_t g_roam_last_sample = 0;
uint32_t g_roam_checks = 0, g_roam_switches = 0, g_roam_failed = 0;
char g_roam_last[24] = "none";     // none|no_better_ap|switching|switched|failed
int8_t g_roam_last_from = 0, g_roam_last_to = 0;  // dBm of the last decision
bool g_roam_target_set = false;    // next staBegin() goes to this BSSID
bool g_roam_switching = false;     // set until the reconnect has finished
uint8_t g_roam_target[6] = {0};
uint8_t g_roam_target_ch = 0;
uint32_t g_roam_moves_at[kRoamMaxPerDay] = {0};  // uptime of the last moves (0 = none)
uint8_t g_roam_blocked[6] = {0};
uint32_t g_roam_blocked_at = 0;                    // 0 = nothing blocked

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void defaults(NetConfig& c) {
  c = NetConfig{};
  c.version = kVersion;
  c.sta_enabled = false;
  c.dhcp = true;
  c.ap_mode = ApMode::Fallback;
  uint8_t mac[6];
  WiFi.macAddress(mac);
  // Unique per device (same suffix as the AP SSID): two boards with the same
  // default "meterscope" collided under meterscope.local (2026-12-03).
  // Only for new configurations: a saved hostname/AP SSID is kept (D34).
  snprintf(c.hostname, sizeof(c.hostname), "wmbusscope-%02x%02x", mac[4], mac[5]);
  snprintf(c.ap_ssid, sizeof(c.ap_ssid), "wMBusScope-%02X%02X", mac[4], mac[5]);
  c.ap_channel = 6;
  c.mdns = true;
  strlcpy(c.ntp_server, "pool.ntp.org", sizeof(c.ntp_server));
  strlcpy(c.timezone, "CET-1CEST,M3.5.0,M10.5.0/3", sizeof(c.timezone));
  // 300 s: switching the phone/laptop to the home WLAN and logging in again
  // on the new address took longer than 120 s in the first real test.
  c.confirm_timeout_s = 300;
}

bool load(Preferences& p, const char* key, NetConfig& c) {
  NetConfig t{};
  if (p.getBytes(key, &t, sizeof(t)) != sizeof(t) || t.version != kVersion) return false;
  t.sta_ssid[32] = t.sta_pass[63] = t.hostname[32] = t.ap_ssid[32] = t.ap_pass[63] = 0;
  t.ntp_server[63] = t.timezone[47] = 0;
  c = t;
  return true;
}

bool save(const char* key, const NetConfig& c) {
  Preferences p;
  if (!p.begin("ms_net", false)) return false;
  const bool ok = p.putBytes(key, &c, sizeof(c)) == sizeof(c);
  p.end();
  return ok;
}

bool setPending(bool on) {
  Preferences p;
  if (!p.begin("ms_net", false)) return false;
  const bool ok = p.putUChar("pending", on ? 1 : 0) == 1;
  p.end();
  return ok;
}

const char* apPass(const NetConfig& c) { return c.ap_pass[0] ? c.ap_pass : core::authApPassword(); }
bool staConfigured(const NetConfig& c) { return c.sta_enabled && c.sta_ssid[0]; }

void log(const char* lvl, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void log(const char* lvl, const char* fmt, ...) {
  char b[120];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  api::serialLog(lvl, "net: %s", b);
}

// ---------------------------------------------------------------- WiFi ops
// AP address that does not overlap the STA subnet (DHCP or static).
IPAddress apIpFor(const NetConfig& c) {
  IPAddress ip = kApIpDefault;
  if (WiFi.isConnected()) {
    const uint32_t sta = static_cast<uint32_t>(WiFi.localIP()), sm = static_cast<uint32_t>(WiFi.subnetMask());
    // IPAddress stores network order; convert
    const uint32_t sta_h = __builtin_bswap32(sta), sm_h = __builtin_bswap32(sm);
    if (netutil::subnetsOverlap(0xC0A80401, 0xFFFFFF00, sta_h, sm_h)) ip = kApIpAlt;
  } else if (!c.dhcp && staConfigured(c) && netutil::subnetsOverlap(0xC0A80401, 0xFFFFFF00, c.ip, c.mask)) {
    ip = kApIpAlt;
  }
  return ip;
}

bool sameApParams(const NetConfig& a, const NetConfig& b) {
  return !strcmp(a.ap_ssid, b.ap_ssid) && !strcmp(a.ap_pass, b.ap_pass) && a.ap_channel == b.ap_channel;
}

void startAp(const NetConfig& c, bool fallback) {
  const IPAddress ip = apIpFor(c);
  const bool open = kOpenSetup && g_setup_open;
  g_ap_ip = ip;
  g_ap_open = open;  // before the AP is up: the web server is restricted from the start
  WiFi.mode(staConfigured(c) ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAPConfig(ip, ip, kApMask);
  const bool ok = WiFi.softAP(c.ap_ssid, open ? nullptr : apPass(c), c.ap_channel, 0, open ? 1 : 4);
  if (kOpenSetup) {
    // Only one client is allowed: free the place soon when a phone has left.
    esp_wifi_set_inactive_time(WIFI_IF_AP, open ? 60 : 300);
    if (open && ok) {
      g_setup_since = nowMs();
      if (!captiveDnsStart(static_cast<uint32_t>(ip)))
        log("warn", "setup WLAN: no DNS, the page does not open by itself");
    }
  }
  g_ap_on = ok;
  g_ap_is_fallback = fallback;
  g_ap_idle_since = nowMs();
  log(ok ? "info" : "error", "AP %s %s ip=%s%s", c.ap_ssid, ok ? "started" : "start failed", ip.toString().c_str(),
      open ? " (open setup WLAN)" : fallback ? " (fallback)" : "");
}

void stopAp() {
  if (!g_ap_on) return;
  captiveDnsStop();
  WiFi.softAPdisconnect(true);
  g_ap_on = false;
  g_ap_open = false;  // after the AP is down
  g_ap_is_fallback = false;
  log("info", "AP stopped");
}

void pingStop();  // link check, see below

void staBegin(const NetConfig& c) {
  // A pending move to a better access point (roaming) applies to this attempt
  // only; every other attempt lets the driver pick the strongest again.
  const bool roam = g_roam_target_set;
  g_roam_target_set = false;
  WiFi.setHostname(c.hostname);
  if (!g_ap_on) WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // apply again once the driver runs (see begin())
  if (c.dhcp) {
    const IPAddress none(0, 0, 0, 0);  // DHCP. Not INADDR_NONE: lwip/sockets.h redefines it (captive_dns.h)
    WiFi.config(none, none, none);
  } else {
    WiFi.config(IPAddress(__builtin_bswap32(c.ip)), IPAddress(__builtin_bswap32(c.gw)),
                IPAddress(__builtin_bswap32(c.mask)), IPAddress(__builtin_bswap32(c.dns1)),
                IPAddress(__builtin_bswap32(c.dns2)));
  }
  g_disconnect_event = false;
  pingStop();
  if (roam) WiFi.begin(c.sta_ssid, c.sta_pass[0] ? c.sta_pass : nullptr, g_roam_target_ch, g_roam_target);
  else WiFi.begin(c.sta_ssid, c.sta_pass[0] ? c.sta_pass : nullptr);
  g_sta = StaState::Connecting;
  g_sta_since = nowMs();
}

// Bring the interfaces to configuration c. Keeps an active AP if `keep_ap`.
void applyRunning(const NetConfig& c, bool keep_ap) {
  const bool had_ap = g_ap_on;
  const NetConfig old = g_running;
  pingStop();  // the link check belongs to the previous STA connection
  WiFi.disconnect(false, true);
  g_mdns_started = false;
  MDNS.end();
  g_running = c;
  g_backoff_ms = 5000;
  g_quick_retries = 0;  // also for the second candidate after a failed one
  const bool sta = staConfigured(c);
  // The open setup WLAN stays as it is until the setup is finished (setupLoop).
  const bool keep_open = g_ap_on && g_ap_open;
  const bool want_ap = keep_open || ((c.ap_mode == ApMode::Always || !sta || (keep_ap && had_ap && c.ap_mode != ApMode::Off)) &&
                                     !(g_setup_open && g_setup_expired));
  if (want_ap) {
    const bool fallback = c.ap_mode != ApMode::Always && sta;
    if (keep_open || (g_ap_on && sameApParams(old, c) && apIpFor(c) == g_ap_ip)) {
      // Same SSID/password/channel/address: keep the AP running, so that the
      // phone that sends the change stays connected while the candidate is
      // tested (2026-12-03: the restart dropped the phone, the user could not
      // confirm). Only the mode changes (STA interface on/off).
      WiFi.mode(sta ? WIFI_AP_STA : WIFI_AP);
      g_ap_is_fallback = fallback;
    } else {
      if (g_ap_on) stopAp();  // restart with new SSID/password/channel/address
      startAp(c, fallback);
    }
  } else {
    stopAp();
  }
  if (sta) staBegin(c);
  else g_sta = StaState::Disabled;
  if (!sta && !want_ap) WiFi.mode(WIFI_OFF);
}

void rollbackNow(const char* reason) {
  {
    Lock l;
    g_txn = Txn::None;
    g_change = ChangeState::Failed;
    strlcpy(g_last_result, reason, sizeof(g_last_result));
  }
  setPending(false);
  log("warn", "candidate rolled back (%s)", reason);
  applyRunning(g_active, true);
}

volatile uint8_t g_last_disc_reason = 0;
volatile uint32_t g_disc_events = 0;

// ---- WLAN transmit power ------------------------------------------------------
// WLAN transmissions cost the 868 MHz receiver of the Heltec V4.3 valid frames
// (bit errors, TEST_REPORT 2026-12-04: without WLAN +7 %, 8.5 dBm +5.5 %), but a
// fixed low power made a board with -80 dBm WLAN hard to reach. Adaptive (D27):
// reduce only while the station link is good, back to full power at once when it
// weakens, the AP is on, a network change or scan runs, or the link drops.
// Build flag MS_WIFI_TX_POWER (0.25 dBm units) fixes the power instead.
#if defined(MS_WIFI_TX_POWER)
constexpr bool kTxAdaptive = false;
#elif defined(MS_BOARD_HELTEC_V4)
constexpr bool kTxAdaptive = true;   // measured benefit on the Heltec V4.3
#else
constexpr bool kTxAdaptive = false;  // T3: no measurement, keep the driver default
#endif
constexpr int8_t kTxFull = 80;             // driver default, 20 dBm
constexpr int8_t kTxReduced = 34;          // 8.5 dBm
constexpr int kTxReduceAtDbm = -60;        // smoothed RSSI at or above -> reduce ...
constexpr uint32_t kTxReduceAfterMs = 60000;  // ... after it stayed there this long
constexpr int kTxRestoreBelowDbm = -68;    // smoothed RSSI below -> full power immediately
constexpr uint32_t kTxSampleMs = 5000;
volatile bool g_tx_reduced = false;
uint32_t g_tx_good_since = 0, g_tx_last_sample = 0, g_tx_changes = 0;
int g_tx_rssi_x4 = 0;  // exponential average of the station RSSI, x4
bool g_tx_rssi_valid = false;

void applyTxPower() {
#ifdef MS_WIFI_TX_POWER
  WiFi.setTxPower(static_cast<wifi_power_t>(MS_WIFI_TX_POWER));
#endif
}

void onWiFiEvent(WiFiEvent_t e, WiFiEventInfo_t info) {
  if (e == ARDUINO_EVENT_WIFI_STA_START || e == ARDUINO_EVENT_WIFI_AP_START) {
    g_tx_reduced = false;  // the driver starts with its default power
    applyTxPower();
  }
  if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    g_disconnect_event = true;
    g_last_disc_reason = info.wifi_sta_disconnected.reason;  // wifi_err_reason_t
    g_disc_events++;
  }
}

// The Arduino status alone is not reliable: after a disconnect with reason
// 2 (AUTH_EXPIRE) WiFi.status() stayed WL_CONNECTED although the station had
// no AP and no IP (test 2026-12-02), so the link was never re-established.
bool staLinkUp() {
  wifi_ap_record_t ap;
  return esp_wifi_sta_get_ap_info(&ap) == ESP_OK && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

// ---- link check -------------------------------------------------------------
// The station can stay "associated" with an IP while no frame passes any
// more (test 2026-12-02: after 36 min no ARP/TCP in either direction, no
// disconnect event, RSSI -51 dBm). The gateway is pinged every 30 s; after it
// answered at least once, 4 missed answers in a row (about 2 min) force a
// reconnect. Gateways that never answer ICMP disable the check.
constexpr uint32_t kPingIntervalMs = 30000;
constexpr uint32_t kPingDeadAfter = 4;
esp_ping_handle_t g_ping = nullptr;
volatile uint32_t g_ping_ok = 0, g_ping_fail_streak = 0, g_ping_fail_total = 0;
uint32_t g_dead_link_reconnects = 0;

void pingOk(esp_ping_handle_t, void*) {
  g_ping_ok++;
  g_ping_fail_streak = 0;
}
void pingTimeout(esp_ping_handle_t, void*) {
  g_ping_fail_streak++;
  g_ping_fail_total++;
}

void pingStop() {
  if (!g_ping) return;
  esp_ping_stop(g_ping);
  esp_ping_delete_session(g_ping);
  g_ping = nullptr;
}

void pingStart() {
  pingStop();
  g_ping_ok = 0;
  g_ping_fail_streak = 0;
  const IPAddress gw = WiFi.gatewayIP();
  if (gw == IPAddress(0, 0, 0, 0)) return;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  ip_addr_t target;
  IP_ADDR4(&target, gw[0], gw[1], gw[2], gw[3]);
  cfg.target_addr = target;
  cfg.count = ESP_PING_COUNT_INFINITE;
  cfg.interval_ms = kPingIntervalMs;
  cfg.timeout_ms = 3000;
  cfg.task_stack_size = 2560;
  cfg.task_prio = 1;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = pingOk;
  cbs.on_ping_timeout = pingTimeout;
  if (esp_ping_new_session(&cfg, &cbs, &g_ping) != ESP_OK) {
    g_ping = nullptr;
    return;
  }
  esp_ping_start(g_ping);
}

// ---------------------------------------------------------------- task
void tryStartScan(uint32_t now);

// The candidate becomes the stored configuration.
void commitCandidate() {
  Lock l;
  const bool first = g_setup_open;
  // After the first setup there is nothing to go back to: the factory settings
  // would mean an AP with a password nobody has seen.
  if (!first) {
    g_prev = g_active;
    g_have_prev = true;
    save("prev", g_prev);
  }
  g_active = g_cand;
  save("active", g_active);
  setPending(false);
  g_txn = Txn::None;
  g_change = ChangeState::Connected;
  strlcpy(g_last_result, "confirmed", sizeof(g_last_result));
  if (first) {
    g_setup_open = false;
    if (g_ap_open) g_setup_done_at = nowMs() | 1;
  }
  api::serialLog("info", "net: candidate confirmed and stored%s", first ? " (first setup finished)" : "");
}

// Life of the open setup WLAN: closes it after the setup or after 15 minutes.
void setupLoop(uint32_t now) {
  if (!kOpenSetup) return;
  captiveDnsPoll();
  if (!g_ap_open) {
    g_setup_done_at = 0;
    return;
  }
  if (g_setup_done_at) {
    const bool sta = staConfigured(g_running);
    const int32_t t = static_cast<int32_t>(now - g_setup_done_at);
    const bool idle = WiFi.softAPgetStationNum() == 0 && t > static_cast<int32_t>(kSetupCloseIdleMs);
    if (t < static_cast<int32_t>(sta ? kSetupCloseStaMs : kSetupCloseApMs) && !(sta && idle)) return;
    g_setup_done_at = 0;
    stopAp();
    if (!sta || g_running.ap_mode == ApMode::Always) startAp(g_running, false);  // now with the password
  } else if (g_txn == Txn::None && !g_scan_running && static_cast<int32_t>(now - g_setup_since) > static_cast<int32_t>(kSetupWlanMs)) {
    g_setup_expired = true;
    stopAp();
    WiFi.mode(WIFI_OFF);
    log("warn", "setup WLAN closed after 15 minutes, power off and on to open it again");
  }
}

void handleRequest(Req r) {
  switch (r) {
    case Req::Apply: {
      NetConfig c;
      { Lock l; c = g_cand; }
      log("info", "testing candidate (sta=%d dhcp=%d ap=%s)", staConfigured(c), c.dhcp, toString(c.ap_mode));
      applyRunning(c, true);
      Lock l;
      g_txn = Txn::Testing;
      g_txn_applied = true;
      g_txn_deadline = nowMs() + (g_auto_confirm ? kAutoConfirmTimeoutMs : kConnectTimeoutMs);
      break;
    }
    case Req::Confirm:
      if (g_txn == Txn::AwaitConfirm) commitCandidate();
      break;
    case Req::Rollback:
      rollbackNow("manual_rollback");
      break;
    case Req::Reset: {
      Preferences p;
      if (p.begin("ms_net", false)) {
        p.clear();
        p.end();
      }
      NetConfig d;
      defaults(d);
      g_roam_enabled = false;
      { Lock l; g_active = d; g_have_prev = false; g_txn = Txn::None; g_change = ChangeState::Failed; strlcpy(g_last_result, "network_reset", sizeof(g_last_result)); }
      log("warn", "network configuration reset to factory defaults");
      if (kOpenSetup) {  // self-built hardware: first setup again, with the open AP
        if (g_ap_on) stopAp();
        g_setup_done_at = 0;
        g_setup_expired = false;
        g_setup_open = true;
      }
      applyRunning(d, false);
      break;
    }
    case Req::Scan:
      tryStartScan(nowMs());  // further attempts from the task loop
      break;
    default:
      break;
  }
}

// A scan needs the STA interface. In AP-only mode (first setup) switch to
// AP+STA first, so that scanNetworks() does not change the mode itself and
// fail on the first attempt (Heltec V4, 2026-12-03). While the station is in a
// connection attempt the driver rejects scans (seen 2026-12-03 with an
// unreachable SSID): retry every 500 ms for up to 10 s instead of failing.
void tryStartScan(uint32_t now) {
  if (static_cast<int32_t>(now - g_scan_retry_at) < 0) return;
  if (g_roam_scanning) {  // the roaming search uses the driver; wait for it
    g_scan_retry_at = now + 200;
    return;
  }
  const wifi_mode_t m = WiFi.getMode();
  if (m == WIFI_OFF) WiFi.mode(WIFI_STA);
  else if (m == WIFI_AP) WiFi.mode(WIFI_AP_STA);
  // WiFi.mode() returns before the STA interface has started; a scan started
  // in that window was accepted but never finished (2026-12-03, Heltec V4).
  if (!(WiFi.getStatusBits() & STA_STARTED_BIT) && now - g_scan_since < kScanStartWindowMs) {
    g_scan_retry_at = now + 100;
    return;
  }
  WiFi.scanDelete();
  const int16_t rc = WiFi.scanNetworks(true, true, false, kScanMsPerChannel);
  if (rc != WIFI_SCAN_FAILED) {
    g_scan_started_at = nowMs();
    Lock l;
    g_scan_started = true;
    return;
  }
  if (now - g_scan_since < kScanStartWindowMs) {
    g_scan_retry_at = now + 500;
    return;
  }
  {
    Lock l;
    g_scan_running = false;
    g_scan_done = true;
    g_scan_count = -1;
  }
  log("warn", "WLAN scan could not be started");
}

void setTxReduced(bool reduced, int rssi_dbm, const char* why) {
  if (esp_wifi_set_max_tx_power(reduced ? kTxReduced : kTxFull) != ESP_OK) return;
  g_tx_reduced = reduced;
  g_tx_changes++;
  log("info", "WLAN tx power %s dBm (rssi %d dBm, %s)", reduced ? "8.5" : "20", rssi_dbm, why);
}

void txPowerControl(uint32_t now, bool eligible) {
  if (!kTxAdaptive) return;
  if (!eligible) {
    g_tx_good_since = 0;
    g_tx_rssi_valid = false;
    if (g_tx_reduced) setTxReduced(false, 0, "link not eligible");
    return;
  }
  if (g_tx_rssi_valid && now - g_tx_last_sample < kTxSampleMs) return;
  g_tx_last_sample = now;
  const int rssi = WiFi.RSSI();
  if (rssi >= 0 || rssi < -100) return;  // no valid reading
  g_tx_rssi_x4 = g_tx_rssi_valid ? (3 * g_tx_rssi_x4 + 4 * rssi) / 4 : 4 * rssi;
  g_tx_rssi_valid = true;
  const int avg = g_tx_rssi_x4 / 4;
  if (g_tx_reduced) {
    if (avg < kTxRestoreBelowDbm || rssi < kTxRestoreBelowDbm - 5) setTxReduced(false, avg, "weak link");
    return;
  }
  if (avg < kTxReduceAtDbm) {
    g_tx_good_since = 0;
  } else if (g_tx_good_since == 0) {
    g_tx_good_since = now ? now : 1;
  } else if (now - g_tx_good_since >= kTxReduceAfterMs) {
    setTxReduced(true, avg, "good link");
  }
}

// ---- roaming (see the constants above) ----------------------------------------
void roamSetLast(const char* what, int from, int to) {
  strlcpy(g_roam_last, what, sizeof(g_roam_last));
  g_roam_last_from = static_cast<int8_t>(from);
  g_roam_last_to = static_cast<int8_t>(to);
}

void roamLoop(uint32_t now, const NetConfig& c, Txn txn) {
  // Outcome of a move: the next connection shows where the station ended up
  // (a failed attempt falls back to the normal connect, which takes the strongest).
  if (g_roam_switching && g_sta == StaState::Connected) {
    g_roam_switching = false;
    const uint8_t* b = WiFi.BSSID();
    if (b && memcmp(b, g_roam_target, 6) == 0) {
      g_roam_switches++;
      roamSetLast("switched", g_roam_last_from, WiFi.RSSI());
      log("info", "roaming: moved to the stronger access point, channel %d, rssi %d dBm", WiFi.channel(), WiFi.RSSI());
    } else {
      g_roam_failed++;
      memcpy(g_roam_blocked, g_roam_target, 6);
      g_roam_blocked_at = now ? now : 1;
      roamSetLast("failed", g_roam_last_from, WiFi.RSSI());
      log("warn", "roaming: target access point not reached, connected to channel %d, rssi %d dBm", WiFi.channel(), WiFi.RSSI());
    }
    g_roam_weak_since = 0;
    g_roam_rssi_valid = false;
  }
  if (g_sta != StaState::Connected) {
    g_roam_weak_since = 0;
    g_roam_rssi_valid = false;
    if (!g_roam_scanning) return;
  }

  // ---- search running: evaluate
  if (g_roam_scanning) {
    int n = WIFI_SCAN_RUNNING;
    if (WiFi.getStatusBits() & WIFI_SCAN_DONE_BIT) {
      n = WiFi.scanComplete();
    } else if (now - g_roam_scan_at > kScanTimeoutMs) {
      esp_wifi_scan_stop();
      n = WIFI_SCAN_FAILED;
    }
    if (n == WIFI_SCAN_RUNNING) return;
    g_roam_scanning = false;
    if (n < 0 || g_sta != StaState::Connected) {
      WiFi.scanDelete();
      roamSetLast("scan_failed", 0, 0);
      log("warn", "roaming: search for access points failed");
      return;
    }
    uint8_t cur[6] = {0};
    const uint8_t* cb = WiFi.BSSID();
    if (cb) memcpy(cur, cb, 6);
    int cur_rssi = WiFi.RSSI();
    int best = -1;
    int best_rssi = -127;
    int count = 0;
    for (int i = 0; i < n; ++i) {
      if (WiFi.SSID(i) != c.sta_ssid) continue;
      const uint8_t* b = WiFi.BSSID(i);
      if (!b) continue;
      count++;
      const int r = WiFi.RSSI(i);
      if (memcmp(b, cur, 6) == 0) {
        cur_rssi = r;  // same measurement as the others
        continue;
      }
      if (g_roam_blocked_at && now - g_roam_blocked_at < kRoamBlockMs && memcmp(b, g_roam_blocked, 6) == 0) continue;
      if (r > best_rssi) { best_rssi = r; best = i; }
    }
    // Moves in the last 24 h (the oldest slot is reused)
    uint8_t moves = 0, oldest = 0;
    for (uint8_t i = 0; i < kRoamMaxPerDay; ++i) {
      if (g_roam_moves_at[i] && now - g_roam_moves_at[i] < 24UL * 3600UL * 1000UL) moves++;
      if (g_roam_moves_at[i] < g_roam_moves_at[oldest]) oldest = i;
    }
    if (best >= 0 && best_rssi >= cur_rssi + kRoamMarginDb && moves >= kRoamMaxPerDay) {
      roamSetLast("day_limit", cur_rssi, best_rssi);
      log("warn", "roaming: stronger access point found, but %u moves in 24 h already", moves);
      WiFi.scanDelete();
      return;
    }
    if (best >= 0 && best_rssi >= cur_rssi + kRoamMarginDb) {
      g_roam_moves_at[oldest] = now ? now : 1;
      memcpy(g_roam_target, WiFi.BSSID(best), 6);
      g_roam_target_ch = static_cast<uint8_t>(WiFi.channel(best));
      g_roam_target_set = true;
      g_roam_switching = true;
      roamSetLast("switching", cur_rssi, best_rssi);
      log("info", "roaming: %d access points, moving from %d dBm to %d dBm (channel %u)", count, cur_rssi, best_rssi,
          g_roam_target_ch);
      WiFi.scanDelete();
      // An ordinary reconnect: Waiting -> staBegin() with the target (above).
      pingStop();
      WiFi.disconnect(false, false);
      g_sta = StaState::Waiting;
      g_sta_since = now;
      g_sta_retry_at = now + 500;
      return;
    }
    roamSetLast("no_better_ap", cur_rssi, best >= 0 ? best_rssi : 0);
    log("info", "roaming: %d access points, none at least %d dB stronger than %d dBm", count, kRoamMarginDb, cur_rssi);
    WiFi.scanDelete();
    return;
  }

  // ---- watch the signal
  if (!g_roam_enabled) {
    g_roam_check_req = false;
    g_roam_weak_since = 0;
    return;
  }
  if (now - g_roam_last_sample >= kRoamSampleMs || !g_roam_rssi_valid) {
    g_roam_last_sample = now;
    const int rssi = WiFi.RSSI();
    if (rssi < 0 && rssi >= -100) {
      g_roam_rssi_x4 = g_roam_rssi_valid ? (3 * g_roam_rssi_x4 + 4 * rssi) / 4 : 4 * rssi;
      g_roam_rssi_valid = true;
      if (g_roam_rssi_x4 / 4 < kRoamWeakDbm) {
        if (g_roam_weak_since == 0) g_roam_weak_since = now ? now : 1;
      } else {
        g_roam_weak_since = 0;
      }
    }
  }
  const bool due = g_roam_weak_since != 0 && now - g_roam_weak_since >= kRoamWeakForMs &&
                   (g_roam_last_check == 0 || now - g_roam_last_check >= kRoamIntervalMs);
  if (!due && !g_roam_check_req) return;
  // Not while a change is tested, the device AP serves clients or a scan runs.
  if (txn != Txn::None || g_ap_on || g_scan_running || g_setup_open) {
    if (g_roam_check_req) {
      g_roam_check_req = false;
      roamSetLast("busy", 0, 0);
    }
    return;
  }
  g_roam_check_req = false;
  g_roam_last_check = now ? now : 1;
  g_roam_checks++;
  WiFi.scanDelete();
  // Only the own network name, active, all channels.
  const int16_t rc = WiFi.scanNetworks(true, false, false, kRoamScanMsPerChannel, 0, c.sta_ssid);
  if (rc == WIFI_SCAN_FAILED) {
    roamSetLast("scan_failed", 0, 0);
    log("warn", "roaming: search for access points could not be started");
    return;
  }
  g_roam_scanning = true;
  g_roam_scan_at = now;
}

void netTask(void*) {
  applyRunning(g_active, false);
  if (g_on_ready) g_on_ready();  // TCP/IP stack exists now
  g_ready = true;
  for (;;) {
    const Req r = g_req;
    if (r != Req::None) {
      g_req = Req::None;
      handleRequest(r);
    }
    const uint32_t now = nowMs();
    const NetConfig& c = g_running;
    const bool sta_cfg = staConfigured(c);
    const wl_status_t st = WiFi.status();

    // ---- STA state machine
    if (sta_cfg) {
      if (g_sta == StaState::Connecting) {
        // While a change is tested the first second may still show the old link.
        if (st == WL_CONNECTED && staLinkUp() &&
            (g_txn != Txn::Testing || static_cast<int32_t>(now - g_sta_since) > 1000)) {
          g_sta = StaState::Connected;
          g_connected_since = now;
          g_backoff_ms = 5000;
          g_quick_retries = 0;
          log("info", "STA connected ip=%s rssi=%d", WiFi.localIP().toString().c_str(), WiFi.RSSI());
          pingStart();
        } else if (g_disconnect_event && g_quick_retries < 3 && static_cast<int32_t>(now - g_sta_since) > 1000) {
          // The driver reported a failed attempt (e.g. 202 AUTH_FAIL, 15
          // 4WAY_HANDSHAKE_TIMEOUT) and does not retry on its own: retry soon
          // instead of waiting for the full connect timeout.
          g_disconnect_event = false;
          g_quick_retries++;
          WiFi.disconnect(false, false);
          g_sta = StaState::Waiting;
          g_sta_retry_at = now + 2000;
          log("warn", "STA attempt failed (reason %u), quick retry %u/3", g_last_disc_reason, g_quick_retries);
        } else if (now - g_sta_since > kConnectTimeoutMs) {
          WiFi.disconnect(false, false);
          g_sta = StaState::Waiting;
          g_sta_retry_at = now + g_backoff_ms;
          log("warn", "STA connect timeout (last reason %u, wifi status %d), retry in %lus", g_last_disc_reason,
              static_cast<int>(st), static_cast<unsigned long>(g_backoff_ms / 1000));
          g_backoff_ms = g_backoff_ms * 2 > 120000 ? 120000 : g_backoff_ms * 2;
        }
      } else if (g_sta == StaState::Connected) {
        const bool dead = g_ping_ok > 0 && g_ping_fail_streak >= kPingDeadAfter;
        if (dead) {
          g_dead_link_reconnects++;
          log("warn", "STA link dead: gateway unreachable for %lu pings, reconnecting",
              static_cast<unsigned long>(g_ping_fail_streak));
        }
        if (st != WL_CONNECTED || g_disconnect_event || !staLinkUp() || dead) {
          g_disconnect_event = false;
          if (st != WL_CONNECTED || !staLinkUp() || dead) {
            pingStop();
            WiFi.disconnect(false, false);  // reset the driver/Arduino state before reconnecting
            g_sta = StaState::Waiting;
            g_sta_since = now;
            g_sta_retry_at = now + 2000;
            g_reconnects++;
            log("warn", "STA disconnected (reason %u)", g_last_disc_reason);
          }
        }
      } else if (g_sta == StaState::Waiting && static_cast<int32_t>(now - g_sta_retry_at) >= 0 &&
                 !(g_scan_running && g_scan_started)) {  // do not start an attempt in the middle of a scan
        staBegin(c);
      }
    }

    // ---- fallback AP
    if (c.ap_mode == ApMode::Fallback && sta_cfg) {
      // nowMs() fresh: g_sta_since may have been set after `now` in this
      // iteration (staBegin above) -> unsigned underflow started the AP early.
      const bool down_long =
          g_sta != StaState::Connected && static_cast<int32_t>(nowMs() - g_sta_since) > static_cast<int32_t>(kFallbackApAfterMs);
      if (!g_ap_on && down_long) startAp(c, true);
      if (g_ap_on && g_ap_is_fallback && g_sta == StaState::Connected && g_txn == Txn::None) {
        if (WiFi.softAPgetStationNum() > 0) g_ap_idle_since = now;
        else if (now - g_ap_idle_since > kFallbackApIdleStopMs) stopAp();
      }
    }

    // ---- transaction
    Txn txn;
    uint32_t deadline;
    bool applied, auto_confirm;
    { Lock l; txn = g_txn; deadline = g_txn_deadline; applied = g_txn_applied; auto_confirm = g_auto_confirm; }
    if (txn == Txn::Testing && applied) {
      const bool ok = !sta_cfg || g_sta == StaState::Connected;
      if (ok && auto_confirm) {
        commitCandidate();
      } else if (ok) {
        Lock l;
        g_txn = Txn::AwaitConfirm;
        g_txn_deadline = now + static_cast<uint32_t>(g_cand.confirm_timeout_s) * 1000;
        strlcpy(g_last_result, "connected_awaiting_confirmation", sizeof(g_last_result));
      } else if (static_cast<int32_t>(now - deadline) >= 0) {
        g_fail_reason = g_last_disc_reason;
        rollbackNow("connect_failed");
      }
    } else if (txn == Txn::AwaitConfirm && static_cast<int32_t>(now - deadline) >= 0) {
      rollbackNow("confirm_timeout");
    }

    setupLoop(nowMs());
    roamLoop(nowMs(), c, txn);

    // ---- services on first connection
    if (g_sta == StaState::Connected) {
      if (!g_ntp_started && c.ntp_server[0]) {
        configTime(0, 0, c.ntp_server);
        g_ntp_started = true;
      }
      if (!g_mdns_started && c.mdns) {
        g_mdns_started = MDNS.begin(c.hostname);
        if (g_mdns_started) MDNS.addService("http", "tcp", 80);
      }
    }

    // ---- WLAN transmit power (station only, no AP clients to serve, no change pending)
    txPowerControl(now, g_sta == StaState::Connected && !g_ap_on && txn == Txn::None && !g_scan_running);

    // ---- scan job
    if (g_scan_running && !g_scan_started) tryStartScan(now);
    if (g_scan_running && g_scan_started) {
      // WiFi.scanComplete() is called only once the driver reported the end
      // (its own 6 s limit would fail scans that are still running).
      int n = WIFI_SCAN_RUNNING;
      const uint32_t took = nowMs() - g_scan_started_at;
      if (WiFi.getStatusBits() & WIFI_SCAN_DONE_BIT) {
        n = WiFi.scanComplete();
      } else if (took > kScanTimeoutMs) {
        esp_wifi_scan_stop();
        n = WIFI_SCAN_FAILED;
        log("warn", "WLAN scan did not finish within %lu ms", static_cast<unsigned long>(kScanTimeoutMs));
      }
      if (n >= 0 || n == WIFI_SCAN_FAILED) {
        Lock l;
        g_scan_count = n >= 0 ? (n > static_cast<int>(kMaxScan) ? kMaxScan : n) : -1;
        for (int i = 0; i < g_scan_count; ++i) {
          strlcpy(g_scan[i].ssid, WiFi.SSID(i).c_str(), sizeof(g_scan[i].ssid));
          const uint8_t* b = WiFi.BSSID(i);
          if (b) memcpy(g_scan[i].bssid, b, 6);
          else memset(g_scan[i].bssid, 0, 6);
          g_scan[i].rssi = static_cast<int8_t>(WiFi.RSSI(i));
          g_scan[i].channel = static_cast<uint8_t>(WiFi.channel(i));
          g_scan[i].enc = static_cast<uint8_t>(WiFi.encryptionType(i));
        }
        WiFi.scanDelete();
        g_scan_running = false;
        g_scan_started = false;
        g_scan_done = true;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

const char* encName(uint8_t e) {
  switch (e) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA2_PSK: return "wpa2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "wpa_wpa2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "wpa2_enterprise";
    case WIFI_AUTH_WPA3_PSK: return "wpa3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa2_wpa3";
    default: return "unknown";
  }
}

void ipStr(uint32_t h, char out[16]) { netutil::formatIPv4(h, out); }

void macStr(const uint8_t* m, char out[18]) {
  snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

void fillConfig(JsonObject o, const NetConfig& c) {
  char b[16];
  JsonObject s = o["sta"].to<JsonObject>();
  s["enabled"] = c.sta_enabled;
  s["ssid"] = static_cast<const char*>(c.sta_ssid);
  s["password_set"] = c.sta_pass[0] != 0;  // never the password itself
  s["dhcp"] = c.dhcp;
  if (!c.dhcp) {
    ipStr(c.ip, b); s["ip"] = b;
    ipStr(c.mask, b); s["mask"] = b;
    s["prefix"] = netutil::prefixFromMask(c.mask);
    ipStr(c.gw, b); s["gateway"] = b;
    if (c.dns1) { ipStr(c.dns1, b); s["dns1"] = b; } else s["dns1"] = nullptr;
    if (c.dns2) { ipStr(c.dns2, b); s["dns2"] = b; } else s["dns2"] = nullptr;
  }
  JsonObject a = o["ap"].to<JsonObject>();
  a["mode"] = toString(c.ap_mode);
  a["ssid"] = static_cast<const char*>(c.ap_ssid);
  a["password"] = c.ap_pass[0] ? "custom" : "device_generated";  // value never exposed
  a["channel"] = c.ap_channel;
  o["hostname"] = static_cast<const char*>(c.hostname);
  o["mdns"] = c.mdns;
  o["ntp_server"] = static_cast<const char*>(c.ntp_server);
  o["timezone"] = static_cast<const char*>(c.timezone);
  o["confirm_timeout_s"] = c.confirm_timeout_s;
}

bool getIp(JsonVariantConst v, uint32_t& out, bool allow_empty) {
  if (v.isNull() || (v.is<const char*>() && v.as<const char*>()[0] == 0)) {
    if (!allow_empty) return false;
    out = 0;
    return true;
  }
  return v.is<const char*>() && netutil::parseIPv4(v.as<const char*>(), out);
}

Result fail(const char* field, const char* reason) {
  Result r;
  r.code = "validation_failed";
  snprintf(r.message, sizeof(r.message), "%s: %s", field, reason);
  return r;
}

Result busy(const char* what) {
  Result r;
  r.code = "conflict";
  strlcpy(r.message, what, sizeof(r.message));
  return r;
}

}  // namespace

// ================================================================ public API
void begin(void (*on_stack_ready)()) {
  g_on_ready = on_stack_ready;
  core::lazyMutex(g_mux);  // may already exist: a command can arrive first
  WiFi.persistent(false);       // configuration lives in our own NVS namespace
  WiFi.setAutoReconnect(false); // reconnects are handled with backoff here
  // Several access points with the same SSID (mesh, repeaters): search all channels
  // and take the strongest. The Arduino default (WIFI_FAST_SCAN) takes the first one
  // it finds (issue 5). Applies to every connection attempt.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setSleep(false);         // no modem sleep: stationary receiver, reachability first (D17)
  WiFi.onEvent(onWiFiEvent);
  defaults(g_active);
  Preferences p;
  g_setup_open = kOpenSetup;
  if (p.begin("ms_net", true)) {
    // "active" is only written when a configuration has been confirmed.
    if (load(p, "active", g_active)) g_setup_open = false;
    g_have_prev = load(p, "prev", g_prev);
    g_roam_enabled = p.getUChar("roam", 0) == 1;  // own key: NetConfig is stored as one blob
    const bool pending = p.getUChar("pending", 0) == 1;
    p.end();
    if (pending) {
      setPending(false);  // unconfirmed candidate before reset -> discard
      strlcpy(g_last_result, "rolled_back_after_reset", sizeof(g_last_result));
      api::serialLog("warn", "net: unconfirmed network candidate discarded after reset");
    }
  }
#ifdef MS_TEST_NO_WIFI
  // A/B test only (ISSUE_HELTEC_EMPFANG candidate 6): radio without any WLAN
  // activity. Stored configuration stays untouched; USB serial API only.
  WiFi.mode(WIFI_OFF);
  api::serialLog("warn", "test build MS_TEST_NO_WIFI: WLAN not started");
  return;
#endif
  xTaskCreatePinnedToCore(netTask, "net", 6144, nullptr, 3, nullptr, 0);
}

void fillBackup(JsonObject o, bool secrets) {
  NetConfig c;
  {
    Lock l;
    c = g_active;
  }
  char b[16];
  JsonObject s = o["sta"].to<JsonObject>();
  s["enabled"] = c.sta_enabled;
  s["ssid"] = static_cast<const char*>(c.sta_ssid);
  s["password_set"] = c.sta_pass[0] != 0;
  if (secrets && c.sta_pass[0]) s["password"] = static_cast<const char*>(c.sta_pass);
  s["dhcp"] = c.dhcp;
  if (!c.dhcp) {
    ipStr(c.ip, b); s["ip"] = b;
    ipStr(c.mask, b); s["mask"] = b;
    ipStr(c.gw, b); s["gateway"] = b;
    if (c.dns1) ipStr(c.dns1, b); else b[0] = 0;
    s["dns1"] = b;
    if (c.dns2) ipStr(c.dns2, b); else b[0] = 0;
    s["dns2"] = b;
  }
  JsonObject a = o["ap"].to<JsonObject>();
  a["mode"] = toString(c.ap_mode);
  a["ssid"] = static_cast<const char*>(c.ap_ssid);
  a["password_set"] = c.ap_pass[0] != 0;  // false: the device's own generated password
  if (secrets && c.ap_pass[0]) a["password"] = static_cast<const char*>(c.ap_pass);
  a["channel"] = c.ap_channel;
  o["hostname"] = static_cast<const char*>(c.hostname);
  o["mdns"] = c.mdns;
  o["ntp_server"] = static_cast<const char*>(c.ntp_server);
  o["timezone"] = static_cast<const char*>(c.timezone);
  o["confirm_timeout_s"] = c.confirm_timeout_s;
  o["roaming"] = roaming();
  wmbus::secureZero(&c, sizeof(c));
}

Result applyCandidate(JsonObjectConst in, bool auto_confirm) {
  NetConfig c;
  {
    Lock l;
    if (g_txn != Txn::None) return busy("another network change is in progress");
    c = g_active;
  }
  JsonObjectConst s = in["sta"];
  if (!s.isNull()) {
    if (s["enabled"].is<bool>()) c.sta_enabled = s["enabled"];
    if (s["ssid"].is<const char*>()) {
      if (!netutil::validSsid(s["ssid"])) return fail("sta.ssid", "1..32 bytes");
      strlcpy(c.sta_ssid, s["ssid"], sizeof(c.sta_ssid));
    }
    // Empty / missing password = unchanged; explicit clear flag required.
    if (s["password_clear"] == true) c.sta_pass[0] = 0;
    if (s["password"].is<const char*>() && s["password"].as<const char*>()[0]) {
      if (!netutil::validWpaPassphrase(s["password"], false)) return fail("sta.password", "8..63 printable ASCII");
      strlcpy(c.sta_pass, s["password"], sizeof(c.sta_pass));
    }
    if (s["dhcp"].is<bool>()) c.dhcp = s["dhcp"];
    if (!c.dhcp) {
      uint32_t ip = c.ip, mask = c.mask, gw = c.gw, d1 = c.dns1, d2 = c.dns2;
      if (!s["ip"].isNull() && !getIp(s["ip"], ip, false)) return fail("sta.ip", "invalid IPv4");
      if (s["prefix"].is<int>()) mask = netutil::maskFromPrefix(s["prefix"]);
      else if (!s["mask"].isNull() && !getIp(s["mask"], mask, false)) return fail("sta.mask", "invalid IPv4");
      if (!s["gateway"].isNull() && !getIp(s["gateway"], gw, false)) return fail("sta.gateway", "invalid IPv4");
      if (!s["dns1"].isNull() && !getIp(s["dns1"], d1, true)) return fail("sta.dns1", "invalid IPv4");
      if (!s["dns2"].isNull() && !getIp(s["dns2"], d2, true)) return fail("sta.dns2", "invalid IPv4");
      const netutil::StaticIpError e = netutil::validateStatic(ip, mask, gw, d1, d2);
      if (e != netutil::StaticIpError::Ok) return fail("sta", netutil::toString(e));
      c.ip = ip; c.mask = mask; c.gw = gw; c.dns1 = d1; c.dns2 = d2;
    }
  }
  if (c.sta_enabled && !c.sta_ssid[0]) return fail("sta.ssid", "required when STA is enabled");
  if (in["hostname"].is<const char*>()) {
    if (!netutil::validHostname(in["hostname"])) return fail("hostname", "a-z 0-9 '-', 1..32");
    strlcpy(c.hostname, in["hostname"], sizeof(c.hostname));
  }
  JsonObjectConst a = in["ap"];
  if (!a.isNull()) {
    if (a["mode"].is<const char*>()) {
      const char* m = a["mode"];
      if (!strcmp(m, "fallback")) c.ap_mode = ApMode::Fallback;
      else if (!strcmp(m, "always")) c.ap_mode = ApMode::Always;
      else if (!strcmp(m, "off")) c.ap_mode = ApMode::Off;
      else return fail("ap.mode", "fallback|always|off");
    }
    if (a["ssid"].is<const char*>()) {
      if (!netutil::validSsid(a["ssid"])) return fail("ap.ssid", "1..32 bytes");
      strlcpy(c.ap_ssid, a["ssid"], sizeof(c.ap_ssid));
    }
    if (a["password_clear"] == true) c.ap_pass[0] = 0;  // back to device generated
    if (a["password"].is<const char*>() && a["password"].as<const char*>()[0]) {
      if (!netutil::validWpaPassphrase(a["password"], false)) return fail("ap.password", "8..63 printable ASCII");
      strlcpy(c.ap_pass, a["password"], sizeof(c.ap_pass));
    }
    if (a["channel"].is<int>()) {
      const int ch = a["channel"];
      if (ch < 1 || ch > 13) return fail("ap.channel", "1..13");
      c.ap_channel = static_cast<uint8_t>(ch);
    }
  }
  if (c.ap_mode == ApMode::Off && !staConfigured(c))
    return fail("ap.mode", "AP cannot be off without a configured STA (lockout protection)");
  if (g_setup_open && !staConfigured(c) && !c.ap_pass[0])
    return fail("ap.password", "required without a home WLAN");
  if (in["mdns"].is<bool>()) c.mdns = in["mdns"];
  if (in["ntp_server"].is<const char*>()) {
    const char* n = in["ntp_server"];
    if (strlen(n) >= sizeof(c.ntp_server)) return fail("ntp_server", "too long");
    strlcpy(c.ntp_server, n, sizeof(c.ntp_server));
  }
  if (in["timezone"].is<const char*>()) {
    const char* z = in["timezone"];
    if (strlen(z) >= sizeof(c.timezone)) return fail("timezone", "too long");
    strlcpy(c.timezone, z, sizeof(c.timezone));
  }
  if (in["confirm_timeout_s"].is<int>()) {
    const int t = in["confirm_timeout_s"];
    if (t < 30 || t > 900) return fail("confirm_timeout_s", "30..900");
    c.confirm_timeout_s = static_cast<uint16_t>(t);
  }
  c.version = kVersion;

  if (!save("cand", c) || !setPending(true)) {
    Result r;
    r.code = "storage_error";
    strlcpy(r.message, "NVS write failed", sizeof(r.message));
    return r;
  }
  {
    Lock l;
    g_cand = c;
    g_txn = Txn::Testing;  // reserve; task sets the real deadline
    g_txn_applied = false;
    g_auto_confirm = auto_confirm || g_setup_open;
    g_change = ChangeState::Running;
    g_txn_deadline = nowMs() + kConnectTimeoutMs + 2000;
    strlcpy(g_last_result, "testing", sizeof(g_last_result));
  }
  g_req = Req::Apply;
  return Result{};
}

Result confirm() {
  {
    Lock l;
    if (g_txn != Txn::AwaitConfirm) return busy("no candidate awaiting confirmation");
  }
  g_req = Req::Confirm;
  return Result{};
}

Result rollback() {
  {
    Lock l;
    if (g_txn == Txn::None) {
      if (!g_have_prev) return busy("no previous configuration stored");
      // Re-apply the previous configuration as a new candidate (needs confirm).
      g_cand = g_prev;
    }
  }
  if (g_txn != Txn::None) {
    g_req = Req::Rollback;
    return Result{};
  }
  save("cand", g_cand);
  setPending(true);
  {
    Lock l;
    g_txn = Txn::Testing;
    g_txn_applied = false;
    g_auto_confirm = false;
    g_change = ChangeState::Running;
    g_txn_deadline = nowMs() + kConnectTimeoutMs + 2000;
  }
  g_req = Req::Apply;
  return Result{};
}

Result setRoaming(bool on) {
  Preferences p;
  if (!p.begin("ms_net", false) || p.putUChar("roam", on ? 1 : 0) != 1) {
    p.end();
    Result r;
    r.code = "storage_error";
    strlcpy(r.message, "NVS write failed", sizeof(r.message));
    return r;
  }
  p.end();
  g_roam_enabled = on;
  log("info", "roaming %s", on ? "enabled" : "disabled");
  return Result{};
}

bool roaming() { return g_roam_enabled; }

Result roamingCheck() {
  if (!g_roam_enabled) return busy("roaming is switched off");
  if (g_sta != StaState::Connected) return busy("not connected to the home WLAN");
  if (g_roam_scanning || g_roam_switching) return busy("a search or move is already running");
  g_roam_check_req = true;
  return Result{};
}

Result resetNetwork() {
  g_req = Req::Reset;
  return Result{};
}

uint32_t startScan() {
  Lock l;
  if (g_scan_running) return 0;
  g_scan_running = true;
  g_scan_started = false;
  g_scan_done = false;
  g_scan_count = 0;
  g_scan_since = nowMs();
  g_scan_retry_at = g_scan_since;
  g_scan_job++;
  g_req = Req::Scan;
  return g_scan_job;
}

bool fillScanJob(uint32_t id, JsonObject o) {
  Lock l;
  if (id == 0 || id != g_scan_job) return false;
  o["id"] = id;
  o["type"] = "network_scan";
  o["state"] = g_scan_running ? "running" : (g_scan_count < 0 ? "failed" : "done");
  if (g_scan_done && g_scan_count >= 0) {
    JsonArray a = o["result"].to<JsonArray>();
    uint8_t cur[6] = {0};
    const bool conn = g_sta == StaState::Connected;
    if (conn) {
      const uint8_t* cb = WiFi.BSSID();
      if (cb) memcpy(cur, cb, 6);
    }
    for (int i = 0; i < g_scan_count; ++i) {
      JsonObject e = a.add<JsonObject>();
      e["ssid"] = g_scan[i].ssid;
      char b[18];
      macStr(g_scan[i].bssid, b);
      e["bssid"] = b;
      e["connected"] = conn && memcmp(cur, g_scan[i].bssid, 6) == 0 && !strcmp(g_scan[i].ssid, g_running.sta_ssid);
      e["hidden"] = g_scan[i].ssid[0] == 0;
      e["rssi_dbm"] = g_scan[i].rssi;
      e["channel"] = g_scan[i].channel;
      e["encryption"] = encName(g_scan[i].enc);
    }
  }
  return true;
}

bool timeSynced() { return time(nullptr) > 1700000000; }

// The process TZ (setenv/tzset) is global and not thread-safe: every
// conversion runs under one lock (display, SD logger and mail task use it).
namespace {
SemaphoreHandle_t g_tz_mux = nullptr;
portMUX_TYPE g_tz_init = portMUX_INITIALIZER_UNLOCKED;
char g_tz_applied[48] = {0};

struct TzLock {
  TzLock() {
    if (g_tz_mux == nullptr) {
      SemaphoreHandle_t m = xSemaphoreCreateMutex();
      portENTER_CRITICAL(&g_tz_init);
      if (g_tz_mux == nullptr) { g_tz_mux = m; m = nullptr; }
      portEXIT_CRITICAL(&g_tz_init);
      if (m) vSemaphoreDelete(m);
    }
    xSemaphoreTake(g_tz_mux, portMAX_DELAY);
    char tz[48];
    {
      Lock l;
      strlcpy(tz, g_active.timezone, sizeof(tz));
    }
    // Compare with the live TZ, not only with what was set here: Arduino's
    // configTime() (NTP start) resets TZ to UTC behind our back (0.9.15: the
    // Heltec wrote UTC as local time because NTP started after the first use).
    const char* want = tz[0] ? tz : "UTC0";
    const char* cur = getenv("TZ");
    if (strcmp(tz, g_tz_applied) != 0 || !cur || strcmp(cur, want) != 0) {
      setenv("TZ", want, 1);
      tzset();
      strlcpy(g_tz_applied, tz, sizeof(g_tz_applied));
    }
  }
  ~TzLock() { xSemaphoreGive(g_tz_mux); }
};
}  // namespace

bool localTime(struct tm& out) {
  if (!timeSynced()) return false;
  return localTimeAt(time(nullptr), out);
}

bool localTimeAt(time_t t, struct tm& out) {
  TzLock l;
  return localtime_r(&t, &out) != nullptr;
}

time_t localMakeTime(struct tm& tmv) {
  TzLock l;
  tmv.tm_isdst = -1;
  return mktime(&tmv);
}

int64_t utcMsForUptime(uint32_t uptime_ms) {
  if (!timeSynced()) return -1;
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const int64_t now_utc = static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
  return now_utc - (static_cast<int64_t>(nowMs()) - uptime_ms);
}

bool staConnected() { return g_sta == StaState::Connected; }
bool staWanted() { return staConfigured(g_running); }
bool apActive() { return g_ap_on; }

bool ready() { return g_ready; }
void hostname(char* out, size_t n) {
  Lock l;
  strlcpy(out, g_active.hostname, n);
}

bool setupOpenWlan() { return g_ap_open; }
bool setupRequired() { return g_setup_open; }
uint32_t apAddress() { return static_cast<uint32_t>(g_ap_ip); }

bool viaSetupWlan(uint32_t remote, uint32_t local) {
  if (!g_ap_open) return false;
  // Both addresses count: the device accepts packets for its home WLAN address
  // on the AP side as well. A forged sender outside the AP subnet gets no
  // answer there, so no TCP connection comes about.
  const uint32_t ap = static_cast<uint32_t>(g_ap_ip), mask = static_cast<uint32_t>(kApMask);
  return g_sta != StaState::Connected || local == ap || (remote & mask) == (ap & mask);
}

ChangeState changeState() {
  Lock l;
  return g_change;
}

bool setupInfo(char* ssid, size_t n_ssid, char* ip, size_t n_ip, bool& open) {
  // Same condition as the password on the OLED (shortStatus): device AP on,
  // no home WLAN configured, generated AP password.
  open = g_ap_open;
  if (!g_ap_on || staConfigured(g_active) || (g_running.ap_pass[0] && !open)) return false;
  strlcpy(ssid, g_running.ap_ssid, n_ssid);
  snprintf(ip, n_ip, "%s", g_ap_ip.toString().c_str());
  return true;
}

void shortStatus(char* l1, size_t n1, char* l2, size_t n2, bool& show_pw) {
  show_pw = false;
  if (g_sta == StaState::Connected) {
    snprintf(l1, n1, "%s", WiFi.localIP().toString().c_str());
  } else if (staConfigured(g_running)) {
    snprintf(l1, n1, "WLAN: %s", toString(g_sta));
  } else {
    snprintf(l1, n1, "WLAN: nicht konfig.");
  }
  if (g_ap_on) {
    snprintf(l2, n2, "AP %s", g_running.ap_ssid);
    // The password is shown on the device display only while no STA is
    // configured (initial setup) – like a router label. Never via network.
    show_pw = !staConfigured(g_active) && (g_ap_open || !g_running.ap_pass[0]);
  } else {
    l2[0] = 0;
  }
}

const char* transactionState() {
  Lock l;
  return toString(g_txn);  // static string
}

void fillStatus(JsonObject o) {
  JsonObject act = o["actual"].to<JsonObject>();
  JsonObject s = act["sta"].to<JsonObject>();
  s["state"] = toString(g_sta);
  s["mac"] = WiFi.macAddress();
  s["hostname"] = g_running.hostname;
  s["reconnects"] = g_reconnects;
  s["disconnect_events"] = g_disc_events;
  JsonObject lc = s["link_check"].to<JsonObject>();
  lc["gateway_ping_ok"] = g_ping_ok;
  lc["gateway_ping_fail_streak"] = g_ping_fail_streak;
  lc["gateway_ping_fail_total"] = g_ping_fail_total;
  lc["dead_link_reconnects"] = g_dead_link_reconnects;
  lc["active"] = g_ping != nullptr;
  wifi_ps_type_t ps = WIFI_PS_NONE;
  esp_wifi_get_ps(&ps);
  s["power_save"] = ps == WIFI_PS_NONE ? "off" : "modem_sleep";
  int8_t txp = 0;
  if (esp_wifi_get_max_tx_power(&txp) == ESP_OK) s["tx_power_dbm"] = txp / 4.0;
  s["tx_power_mode"] = !kTxAdaptive ? "fixed" : (g_tx_reduced ? "adaptive_reduced" : "adaptive_full");
  s["tx_power_changes"] = g_tx_changes;
  s["last_disconnect_reason"] = g_last_disc_reason;
  if (g_sta == StaState::Connected) {
    s["ssid"] = WiFi.SSID();
    s["rssi_dbm"] = WiFi.RSSI();
    s["channel"] = WiFi.channel();
    s["bssid"] = WiFi.BSSIDstr();
    s["ip"] = WiFi.localIP().toString();
    s["mask"] = WiFi.subnetMask().toString();
    s["gateway"] = WiFi.gatewayIP().toString();
    s["dns1"] = WiFi.dnsIP(0).toString();
    s["dns2"] = WiFi.dnsIP(1).toString();
    s["dhcp"] = g_running.dhcp;
    s["connected_for_s"] = (nowMs() - g_connected_since) / 1000;
  }
  JsonObject a = act["ap"].to<JsonObject>();
  a["active"] = g_ap_on;
  if (g_ap_on) {
    a["ssid"] = g_running.ap_ssid;
    a["ip"] = g_ap_ip.toString();
    a["clients"] = WiFi.softAPgetStationNum();
    a["channel"] = WiFi.channel();
    a["fallback"] = g_ap_is_fallback;
  }
  JsonObject t = act["time"].to<JsonObject>();
  t["synced"] = timeSynced();
  if (timeSynced()) t["utc_s"] = static_cast<int64_t>(time(nullptr));
  act["mdns"] = g_mdns_started;

  JsonObject rm = o["roaming"].to<JsonObject>();
  rm["enabled"] = static_cast<bool>(g_roam_enabled);
  rm["state"] = g_roam_scanning ? "searching" : g_roam_last;
  rm["checks"] = g_roam_checks;
  rm["switches"] = g_roam_switches;
  rm["failed"] = g_roam_failed;
  if (g_roam_last_check) rm["last_check_s_ago"] = (nowMs() - g_roam_last_check) / 1000;
  if (g_roam_last_from) rm["last_from_dbm"] = g_roam_last_from;
  if (g_roam_last_to) rm["last_to_dbm"] = g_roam_last_to;
  if (g_roam_enabled && g_roam_rssi_valid) rm["rssi_avg_dbm"] = g_roam_rssi_x4 / 4;
  if (g_roam_weak_since) rm["weak_for_s"] = (nowMs() - g_roam_weak_since) / 1000;
  rm["weak_below_dbm"] = kRoamWeakDbm;
  rm["weak_for_min_s"] = kRoamWeakForMs / 1000;
  rm["min_interval_s"] = kRoamIntervalMs / 1000;
  rm["margin_db"] = kRoamMarginDb;
  rm["max_per_day"] = kRoamMaxPerDay;

  Lock l;
  fillConfig(o["saved"].to<JsonObject>(), g_active);
  JsonObject tx = o["transaction"].to<JsonObject>();
  tx["state"] = toString(g_txn);
  tx["last_result"] = g_last_result;
  if (!strcmp(g_last_result, "connect_failed") && g_fail_reason) tx["sta_reason"] = g_fail_reason;
  if (g_txn != Txn::None) {
    const int32_t rem = static_cast<int32_t>(g_txn_deadline - nowMs());
    tx["seconds_remaining"] = rem > 0 ? rem / 1000 : 0;
    fillConfig(tx["candidate"].to<JsonObject>(), g_cand);
    if (g_txn == Txn::AwaitConfirm && g_sta == StaState::Connected) {
      tx["new_ip"] = WiFi.localIP().toString();
      tx["new_hostname"] = g_cand.hostname;
    }
  }
  o["previous_available"] = g_have_prev;
  if (kOpenSetup) {
    JsonObject su = o["setup"].to<JsonObject>();
    su["required"] = static_cast<bool>(g_setup_open);
    su["open_wlan"] = static_cast<bool>(g_ap_open);
    if (g_ap_open && g_setup_open) {
      const int32_t rem = static_cast<int32_t>(kSetupWlanMs) - static_cast<int32_t>(nowMs() - g_setup_since);
      su["seconds_remaining"] = rem > 0 ? rem / 1000 : 0;
    }
  }
}

}  // namespace net
