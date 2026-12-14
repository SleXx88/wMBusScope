#include "core/ota_online.h"
#include "fw_features.h"
#include "fw_version.h"
#include "mail_service.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <math.h>
#include <memory>
#include <new>
#include <string.h>
#include <time.h>

#include "api/serial_api.h"
#include "core/system_info.h"
#include "core/lazy_mutex.h"
#include "costs/costs.h"
#include "mqtt/mqtt_service.h"
#include "network/net_manager.h"
#include "scanner/meters.h"
#include "scanner/rx_types.h"
#include "smtp_client.h"
#include "storage/sd_log.h"
#include "wmbus_records.h"

namespace mail {

namespace {

constexpr const char* kNs = "ms_mail";
constexpr uint8_t kCfgVersion = 1;
constexpr uint8_t kPersistVersion = 1;
constexpr uint32_t kJobBase = 4000000;
constexpr uint32_t kReportWindowMin = 180;  // a report is sent up to 3 h after its time
constexpr uint32_t kRetryMs[] = {5UL * 60000UL, 15UL * 60000UL, 30UL * 60000UL};
constexpr uint8_t kMaxAttempts = 4;
constexpr size_t kQueue = 4;
constexpr size_t kLog = 6;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// ---- configuration ----------------------------------------------------------------
// kNoCosts is inverted so that stored configurations from before 1.0.0 get
// the costs without a migration (bit 32 was always 0).
enum ContentBit : uint8_t { kReadings = 1, kConsumption = 2, kDailyTable = 4, kReception = 8, kSystem = 16, kNoCosts = 32 };

struct Config {
  uint8_t version = kCfgVersion;
  bool enabled = false;
  char host[65] = {0};
#if MS_FEATURE_TLS
  uint16_t port = 587;
  uint8_t security = static_cast<uint8_t>(Security::StartTls);
#else
  uint16_t port = 25;  // no TLS in this firmware (fw_features.h)
  uint8_t security = static_cast<uint8_t>(Security::None);
#endif
  bool verify = true;
  char user[65] = {0};
  char pass[65] = {0};  // write-only
  char from[65] = {0};
  char from_name[33] = "wMBusScope";
  char to[161] = {0};   // up to 3 addresses, comma separated
  bool daily = false;
  uint16_t daily_min = 7 * 60;
  bool weekly = false;
  uint8_t weekly_day = 1;  // 1 = Monday .. 7 = Sunday
  uint16_t weekly_min = 7 * 60;
  bool monthly = false;
  uint8_t monthly_day = 1;  // 1..28
  uint16_t monthly_min = 7 * 60;
  uint8_t content = kReadings | kConsumption | kDailyTable | kReception | kSystem;
  bool a_silent = true;
  uint16_t silent_h = 12;
  bool a_status = true;
  bool a_limit = false;
  float limit = 1.0f;  // per day, in the meter's unit (m³ for water)
  bool a_leak = false;
  bool a_sd = true;
  bool a_restart = true;
  uint8_t repeat_h = 24;
};

SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(core::lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};
Config g_cfg;  // g_mux

// ---- persistent report state ---------------------------------------------------------
enum class Kind : uint8_t { Daily = 0, Weekly = 1, Monthly = 2, Alert = 3, Test = 4 };
const char* kindKey(Kind k) {
  static const char* const n[] = {"daily", "weekly", "monthly", "alert", "test"};
  return n[static_cast<uint8_t>(k)];
}

struct Base {
  char id[9];
  char unit[8];
  uint8_t dec;
  double v;
  int64_t utc_ms;
};
struct Persist {  // stored layout: eight meters, never change (D72)
  uint8_t version = kPersistVersion;
  uint32_t last_key[3] = {0, 0, 0};  // local date (YYYYMMDD) of the last regular report
  Base base[3][scanner::kMetersPerBlock] = {};
  uint32_t sent_total = 0;
};
Persist g_p;  // mail task (+ g_mux for reads)
// Report references of meters 9 and up (NVS "st2"), only on boards that take them.
struct Persist2 {
  uint8_t version = kPersistVersion;
  Base base[3][scanner::kMetersPerBlock] = {};
};
Persist2* g_p2 = nullptr;
size_t baseCount() { return g_p2 ? 2 * scanner::kMetersPerBlock : scanner::kMetersPerBlock; }
Base& baseAt(size_t kind, size_t i) {
  return i < scanner::kMetersPerBlock ? g_p.base[kind][i] : g_p2->base[kind][i - scanner::kMetersPerBlock];
}

// ---- runtime -----------------------------------------------------------------------------
struct Item {
  bool used = false;
  Kind kind = Kind::Test;
  bool preview = false;
  uint32_t job_id = 0;
  uint8_t attempts = 0;
  uint32_t next_ms = 0;
  uint32_t key = 0;  // report date key
  char subject[90] = {0};
  char text[210] = {0};
};
Item g_q[kQueue];  // g_mux

struct LogEntry {
  int64_t utc_ms = 0;
  uint32_t job_id = 0;
  Kind kind = Kind::Test;
  bool ok = false;
  bool final_attempt = false;
  const char* code = nullptr;
  char detail[64] = {0};
  char subject[52] = {0};
};
LogEntry g_log[kLog];  // g_mux
size_t g_log_head = 0, g_log_n = 0;

struct JobState {
  uint32_t id = 0;
  uint8_t phase = 0;  // 1 queued, 2 running, 3 done
  bool ok = false;
  const char* code = nullptr;
  char detail[96] = {0};
  uint32_t duration_ms = 0;
};
JobState g_jobs[2];  // g_mux
uint32_t g_job_seq = 0;

Config* g_test_cfg = nullptr;  // candidate of a pending test (g_mux), deleted after use

// sender task hand-over
Item g_tx_item;
Config* g_tx_cfg = nullptr;  // owned by the sender task while it runs
SmtpResult g_tx_res;
volatile bool g_tx_busy = false, g_tx_done = false;
volatile uint32_t g_sent = 0, g_failed = 0;
const char* volatile g_last_error = nullptr;

// alert state per meter (mail task)
enum AlertType : uint8_t { kSilent = 0, kStatus, kLimit, kLeak, kAlertTypes };
struct MeterAlert {
  char id[9] = {0};
  bool active[kAlertTypes] = {};
  uint32_t last_ms[kAlertTypes] = {};
  uint32_t seen_updates = 0;
  bool has_last = false;
  double last_v = 0;
  uint32_t last_change_ms = 0, quiet_ok_ms = 0, observe_ms = 0;
  uint32_t day_date = 0;
  double day_ref = 0;
  bool day_ref_ok = false;
  uint32_t limit_sent_date = 0;
};
std::unique_ptr<MeterAlert[]> g_mas;  // metersCapacity() entries, allocated in begin()
struct AlertRange {  // for (auto& a : g_ma)
  MeterAlert* begin() const { return g_mas.get(); }
  MeterAlert* end() const { return g_mas ? g_mas.get() + scanner::metersCapacity() : nullptr; }
} g_ma;
bool g_sd_active = false;
uint32_t g_sd_last_ms = 0;
bool g_restart_pending = false;
const char* g_restart_reason = nullptr;

// Large temporaries, allocated only while alerts are checked or a mail is
// built (mail task and sender never use them at the same time).
struct Scratch {
  // metersCapacity() entries each
  std::unique_ptr<scanner::MeterEntry[]> snap{new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()]};
  std::unique_ptr<costs::Summary[]> cost{new (std::nothrow) costs::Summary[scanner::metersCapacity()]};  // computed before the SMTP session (D64)
  scanner::ExtrasSnapshot xs;
  storage::DayRow rows[32];
  Base base[scanner::kMaxMeters];
  bool cost_ok[scanner::kMaxMeters] = {};
};
Scratch* g_s = nullptr;
struct ScratchUse {
  bool ok;
  ScratchUse() {
    g_s = new (std::nothrow) Scratch();
    ok = g_s && g_s->snap && g_s->cost;
  }
  ~ScratchUse() {
    delete g_s;
    g_s = nullptr;
  }
};

// ---- helpers ------------------------------------------------------------------------------------
bool validText(const char* s, size_t max) {
  const size_t n = strlen(s);
  if (n > max) return false;
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x20 || c == 0x7F) return false;
  }
  return true;
}

bool validHost(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n > 64) return false;
  for (size_t i = 0; i < n; ++i)
    if (!isalnum(static_cast<unsigned char>(s[i])) && s[i] != '.' && s[i] != '-') return false;
  return true;
}

bool validAddr(const char* s) {
  const size_t n = strlen(s);
  const char* at = strchr(s, '@');
  if (n < 3 || n > 64 || !at || at == s || strchr(at + 1, '@') || !strchr(at + 1, '.')) return false;
  for (const char* p = s; *p; ++p) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (!isalnum(c) && !strchr("._%+-@", c)) return false;
  }
  const char* d = at + 1;
  return *d && *d != '.' && d[strlen(d) - 1] != '.';
}

// Splits the comma separated recipient list into `out` (copy in buf).
size_t splitRecipients(const char* list, char* buf, size_t cap, const char** out, size_t max) {
  strlcpy(buf, list, cap);
  size_t n = 0;
  char* save = nullptr;
  for (char* t = strtok_r(buf, ",; ", &save); t && n < max; t = strtok_r(nullptr, ",; ", &save)) out[n++] = t;
  return n;
}

bool parseTime(const char* s, uint16_t& minutes) {
  int h, m;
  if (!s || strlen(s) != 5 || s[2] != ':' || sscanf(s, "%2d:%2d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59)
    return false;
  minutes = static_cast<uint16_t>(h * 60 + m);
  return true;
}

void fmtTime(uint16_t minutes, char* out, size_t cap) { snprintf(out, cap, "%02u:%02u", minutes / 60, minutes % 60); }

const char* securityStr(uint8_t s) {
  switch (static_cast<Security>(s)) {
    case Security::None: return "none";
    case Security::StartTls: return "starttls";
    case Security::Tls: return "tls";
  }
  return "starttls";
}

void loadConfig(Config& c) {
  c = Config{};
  Preferences p;
  if (!p.begin(kNs, true)) return;
  if (p.getBytesLength("cfg") == sizeof(Config)) {
    Config t;
    p.getBytes("cfg", &t, sizeof(t));
    if (t.version == kCfgVersion) c = t;
  }
  if (p.getBytesLength("st") == sizeof(Persist)) {
    Persist t;
    p.getBytes("st", &t, sizeof(t));
    if (t.version == kPersistVersion) g_p = t;
  }
  if (g_p2 && p.isKey("st2") && p.getBytesLength("st2") == sizeof(Persist2)) {
    p.getBytes("st2", g_p2, sizeof(Persist2));
    if (g_p2->version != kPersistVersion) *g_p2 = Persist2{};
  }
  p.end();
  // defensive termination
  c.host[64] = c.user[64] = c.pass[64] = c.from[64] = c.from_name[32] = c.to[160] = 0;
}

bool saveConfig(const Config& c) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("cfg", &c, sizeof(c)) == sizeof(c);
  p.end();
  return ok;
}

bool savePersist() {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  bool ok = p.putBytes("st", &g_p, sizeof(g_p)) == sizeof(g_p);
  if (g_p2) {
    bool any = false;
    for (const auto& kind : g_p2->base)
      for (const Base& b : kind) any = any || b.id[0];
    if (any) ok = p.putBytes("st2", g_p2, sizeof(Persist2)) == sizeof(Persist2) && ok;
    else if (p.isKey("st2")) p.remove("st2");
  }
  p.end();
  return ok;
}

Result buildCandidate(JsonObjectConst in, const Config& base, Config& c) {
  c = base;
  auto flag = [&](const char* k, bool& dst) -> Result {
    JsonVariantConst v = in[k];
    if (v.isNull()) return {};
    if (!v.is<bool>()) return {"invalid_argument", "boolean expected"};
    dst = v.as<bool>();
    return {};
  };
  auto num = [&](const char* k, int lo, int hi, int& dst, const char* msg) -> Result {
    JsonVariantConst v = in[k];
    if (v.isNull()) return {};
    if (!v.is<int>() || v.as<int>() < lo || v.as<int>() > hi) return {"invalid_argument", msg};
    dst = v.as<int>();
    return {};
  };
  auto time = [&](const char* k, uint16_t& dst, const char* msg) -> Result {
    JsonVariantConst v = in[k];
    if (v.isNull()) return {};
    if (!v.is<const char*>() || !parseTime(v.as<const char*>(), dst)) return {"invalid_argument", msg};
    return {};
  };
  auto str = [&](const char* k, char* dst, size_t cap, const char* msg, bool (*ok)(const char*)) -> Result {
    JsonVariantConst v = in[k];
    if (v.isNull()) return {};
    if (!v.is<const char*>()) return {"invalid_argument", msg};
    const char* s = v.as<const char*>();
    if (strlen(s) >= cap || (*s && ok && !ok(s)) || !validText(s, cap - 1)) return {"invalid_argument", msg};
    strlcpy(dst, s, cap);
    return {};
  };
  Result r;
  if ((r = flag("enabled", c.enabled)).code) return r;
  if ((r = str("host", c.host, sizeof(c.host), "host: hostname or IPv4 address", validHost)).code) return r;
  int v = c.port;
  if ((r = num("port", 1, 65535, v, "port: 1..65535")).code) return r;
  c.port = static_cast<uint16_t>(v);
  if (!in["security"].isNull()) {
    const char* s = in["security"] | "";
    if (!strcmp(s, "none")) c.security = static_cast<uint8_t>(Security::None);
    else if (!strcmp(s, "starttls")) c.security = static_cast<uint8_t>(Security::StartTls);
    else if (!strcmp(s, "tls")) c.security = static_cast<uint8_t>(Security::Tls);
    else return {"invalid_argument", "security: tls|starttls|none"};
#if !MS_FEATURE_TLS
    if (c.security != static_cast<uint8_t>(Security::None))
      return {"not_supported", "Diese Firmware enthält kein TLS (zu wenig Flash): nur unverschlüsselt an einen Server im eigenen Netz"};
#endif
  }
  if ((r = flag("verify_certificate", c.verify)).code) return r;
  if ((r = str("username", c.user, sizeof(c.user), "username: max. 64 characters", nullptr)).code) return r;
  if ((r = str("from", c.from, sizeof(c.from), "from: e-mail address", validAddr)).code) return r;
  if ((r = str("from_name", c.from_name, sizeof(c.from_name), "from_name: max. 32 characters", nullptr)).code) return r;
  if (!in["recipients"].isNull()) {
    if (!in["recipients"].is<const char*>()) return {"invalid_argument", "recipients: comma separated addresses"};
    const char* s = in["recipients"];
    if (strlen(s) >= sizeof(c.to)) return {"invalid_argument", "recipients: too long"};
    char buf[161];
    const char* list[4];
    const size_t n = splitRecipients(s, buf, sizeof(buf), list, 4);
    if (n > 3) return {"invalid_argument", "recipients: at most 3 addresses"};
    c.to[0] = 0;
    for (size_t i = 0; i < n; ++i) {
      if (!validAddr(list[i])) return {"invalid_argument", "recipients: invalid e-mail address"};
      if (i) strlcat(c.to, ", ", sizeof(c.to));
      strlcat(c.to, list[i], sizeof(c.to));
    }
  }
  // reports
  if ((r = flag("daily_enabled", c.daily)).code) return r;
  if ((r = time("daily_time", c.daily_min, "daily_time: HH:MM")).code) return r;
  if ((r = flag("weekly_enabled", c.weekly)).code) return r;
  v = c.weekly_day;
  if ((r = num("weekly_day", 1, 7, v, "weekly_day: 1 (Monday) .. 7 (Sunday)")).code) return r;
  c.weekly_day = static_cast<uint8_t>(v);
  if ((r = time("weekly_time", c.weekly_min, "weekly_time: HH:MM")).code) return r;
  if ((r = flag("monthly_enabled", c.monthly)).code) return r;
  v = c.monthly_day;
  if ((r = num("monthly_day", 1, 28, v, "monthly_day: 1..28")).code) return r;
  c.monthly_day = static_cast<uint8_t>(v);
  if ((r = time("monthly_time", c.monthly_min, "monthly_time: HH:MM")).code) return r;
  struct Bit { const char* k; uint8_t b; };
  static const Bit bits[] = {{"content_readings", kReadings}, {"content_consumption", kConsumption},
                             {"content_daily_table", kDailyTable}, {"content_reception", kReception},
                             {"content_system", kSystem}};
  for (const auto& b : bits) {
    bool on = c.content & b.b;
    if ((r = flag(b.k, on)).code) return r;
    c.content = on ? (c.content | b.b) : (c.content & ~b.b);
  }
  {
    bool on = !(c.content & kNoCosts);
    if ((r = flag("content_costs", on)).code) return r;
    c.content = on ? (c.content & ~kNoCosts) : (c.content | kNoCosts);
  }
  // alerts
  if ((r = flag("alert_silent", c.a_silent)).code) return r;
  v = c.silent_h;
  if ((r = num("alert_silent_hours", 1, 168, v, "alert_silent_hours: 1..168")).code) return r;
  c.silent_h = static_cast<uint16_t>(v);
  if ((r = flag("alert_status", c.a_status)).code) return r;
  if ((r = flag("alert_limit", c.a_limit)).code) return r;
  if (!in["alert_limit_value"].isNull()) {
    if (!in["alert_limit_value"].is<float>()) return {"invalid_argument", "alert_limit_value: number"};
    const float f = in["alert_limit_value"].as<float>();
    if (!(f > 0 && f < 1e6f)) return {"invalid_argument", "alert_limit_value: > 0"};
    c.limit = f;
  }
  if ((r = flag("alert_leak", c.a_leak)).code) return r;
  if ((r = flag("alert_sd", c.a_sd)).code) return r;
  if ((r = flag("alert_restart", c.a_restart)).code) return r;
  v = c.repeat_h;
  if ((r = num("alert_repeat_hours", 1, 168, v, "alert_repeat_hours: 1..168")).code) return r;
  c.repeat_h = static_cast<uint8_t>(v);

  // password: write-only (same rules as MQTT, D14)
  bool pass_given = false;
  JsonVariantConst pv = in["password"];
  if (!pv.isNull()) {
    if (!pv.is<const char*>()) return {"invalid_argument", "password: string expected"};
    const char* s = pv.as<const char*>();
    if (*s) {
      if (strlen(s) >= sizeof(c.pass) || !validText(s, 64)) return {"invalid_argument", "password: max. 64 characters"};
      strlcpy(c.pass, s, sizeof(c.pass));
      pass_given = true;
    }
  }
  bool clear = false;
  if ((r = flag("password_clear", clear)).code) return r;
  if (clear) c.pass[0] = 0;
  const bool target_changed = strcmp(c.host, base.host) != 0 || c.port != base.port || strcmp(c.user, base.user) != 0;
  if (base.pass[0] && target_changed && !pass_given && !clear)
    return {"password_required", "server, port or user changed: enter the password again (or set password_clear)"};
  if (c.security == static_cast<uint8_t>(Security::None) && c.user[0])
    return {"invalid_argument", "login only with TLS or STARTTLS (password would be sent unencrypted)"};
  if (c.enabled) {
    if (!c.host[0]) return {"invalid_argument", "host required when e-mail is enabled"};
    if (!c.from[0]) return {"invalid_argument", "from address required"};
    if (!c.to[0]) return {"invalid_argument", "at least one recipient required"};
  }
  return {};
}

// ---- formatting -----------------------------------------------------------------------------------
const char* unitDisplay(const char* u) {
  if (!strcmp(u, "m3")) return "m³";
  if (!strcmp(u, "m3/h")) return "m³/h";
  return u;
}

// German number format (decimal comma)
void fmtNum(double v, uint8_t dec, char* out, size_t cap) {
  snprintf(out, cap, "%.*f", dec, v);
  if (char* d = strchr(out, '.')) *d = ',';
}

void fmtMoney(double v, const char* cur, char* out, size_t cap) {
  fmtNum(v, 2, out, cap);
  strlcat(out, " ", cap);
  strlcat(out, costs::currencySymbol(cur), cap);
}

void fmtLocal(int64_t utc_ms, char* out, size_t cap, bool with_time = true) {
  struct tm t;
  if (utc_ms <= 0 || !net::localTimeAt(static_cast<time_t>(utc_ms / 1000), t)) {
    strlcpy(out, "–", cap);
    return;
  }
  strftime(out, cap, with_time ? "%d.%m.%Y %H:%M" : "%d.%m.%Y", &t);
}

void fmtAgo(uint32_t ms, char* out, size_t cap) {
  const uint32_t s = ms / 1000;
  if (s < 120) snprintf(out, cap, "vor %lu s", static_cast<unsigned long>(s));
  else if (s < 7200) snprintf(out, cap, "vor %lu min", static_cast<unsigned long>(s / 60));
  else if (s < 172800) snprintf(out, cap, "vor %lu h", static_cast<unsigned long>(s / 3600));
  else snprintf(out, cap, "vor %lu Tagen", static_cast<unsigned long>(s / 86400));
}

double valueOf(const scanner::ValueSnapshot& v) { return static_cast<double>(v.mantissa) * pow(10.0, v.exp10); }
uint8_t decOf(const scanner::ValueSnapshot& v) { return v.exp10 < 0 ? static_cast<uint8_t>(-v.exp10) : 0; }

// Status of a meter from the TPL status byte and the manufacturer battery flags.
const char* statusText(const scanner::ExtrasSnapshot& x) {
  const uint8_t st = x.has_status ? x.status : 0;
  if (st & 0x08) return "Dauerfehler gemeldet";
  if (scanner::batteryWarning(x)) return "Batterie schwach";
  if (st & 0x10) return "vorübergehender Fehler";
  if ((st & 0x03) >= 2) return "Gerät meldet Fehler";  // application status error/abnormal (01 = busy is fine)
  return "ok";
}

// ---- body -------------------------------------------------------------------------------------------
struct BodyCtx {
  const Item* item;
  const Config* cfg;
  size_t n;  // meters in g_s->snap
  int64_t now_utc;
};

void row(Writer& w, bool html, const char* label, const char* value) {
  if (html) {
    w.print("<tr><td style=\"padding:3px 12px 3px 0;color:#666\">");
    w.text(label);
    w.print("</td><td style=\"padding:3px 0\">");
    w.text(value);
    w.print("</td></tr>\n");
  } else {
    w.printf("  %-28s %s\n", label, value);
  }
}

void meterSection(Writer& w, bool html, const BodyCtx& c, size_t i) {
  const scanner::MeterEntry& e = g_s->snap[i];
  const scanner::ValueSnapshot& v = e.stats.value;
  const Kind kind = c.item->kind;
  const uint8_t content = kind == Kind::Alert || kind == Kind::Test ? (kReadings | kReception) : c.cfg->content;
  char title[64], b[96], t[40];
  snprintf(title, sizeof(title), "%s (%s)", e.cfg.name[0] ? e.cfg.name : "Zähler", e.cfg.id);
  if (html) {
    w.print("<h3 style=\"margin:18px 0 6px;font-size:15px\">");
    w.text(title);
    w.print("</h3><table style=\"border-collapse:collapse;font-size:14px\">\n");
  } else {
    w.printf("\n%s\n", title);
  }
  const uint32_t now = nowMs();
  if (content & kReadings) {
    if (v.has_value) {
      fmtNum(valueOf(v), decOf(v), b, sizeof(b));
      strlcat(b, " ", sizeof(b));
      strlcat(b, unitDisplay(v.unit), sizeof(b));
      row(w, html, e.point.offset_u ? "Stand der Messstelle" : "Zählerstand", b);
      if (e.point.offset_u) {  // after a meter change (D67): what the meter itself shows
        wmbus::formatDecimal(e.stats.dev_mantissa, e.stats.dev_exp10, t, sizeof(t));
        snprintf(b, sizeof(b), "%s %s", t, unitDisplay(v.unit));
        row(w, html, "Anzeige am Zähler", b);
      }
      if (v.restored) row(w, html, "Hinweis", "Wert von vor dem letzten Neustart");
      else if (v.utc_ms > 0) {
        fmtLocal(v.utc_ms, t, sizeof(t));
        row(w, html, "Stand vom", t);
      }
    } else {
      row(w, html, "Zählerstand", "kein Wert (verschlüsselt oder noch nicht empfangen)");
    }
    if (scanner::metersExtras(e.cfg.id, g_s->xs)) {
      const scanner::ExtraSnap& mv = g_s->xs.v[static_cast<size_t>(wmbus::Extra::MonthValue)];
      const scanner::ExtraSnap& md = g_s->xs.v[static_cast<size_t>(wmbus::Extra::MonthDate)];
      if (mv.present) {
        const double m = mv.mantissa * pow(10.0, mv.exp10);
        fmtNum(m, mv.exp10 < 0 ? -mv.exp10 : 0, b, sizeof(b));
        strlcat(b, " ", sizeof(b));
        strlcat(b, unitDisplay(mv.unit), sizeof(b));
        if (md.present && md.date_valid) {
          snprintf(t, sizeof(t), "Stichtag %02u.%02u.%04u", md.day, md.month, md.year);
          row(w, html, t, b);
        } else {
          row(w, html, "Stichtagswert Monatsende", b);
        }
      }
      if (strcmp(statusText(g_s->xs), "ok") != 0) row(w, html, "Gerätestatus", statusText(g_s->xs));
    }
  }
  if ((content & kConsumption) && kind <= Kind::Monthly) {
    const Base* base = nullptr;
    for (size_t k = 0; k < baseCount(); ++k) {
      const Base& bb = baseAt(static_cast<uint8_t>(kind), k);
      if (bb.id[0] && !strcmp(bb.id, e.point.id)) base = &bb;
    }
    if (!v.has_value) {
      row(w, html, "Verbrauch", "–");
    } else if (!base || strcmp(base->unit, v.unit) != 0) {
      row(w, html, "Verbrauch", "– (erster Bericht, Ausgangswert ab jetzt gespeichert)");
    } else {
      fmtNum(valueOf(v) - base->v, decOf(v), b, sizeof(b));
      strlcat(b, " ", sizeof(b));
      strlcat(b, unitDisplay(v.unit), sizeof(b));
      fmtLocal(base->utc_ms, t, sizeof(t));
      char label[64];
      snprintf(label, sizeof(label), "Verbrauch seit %s", t);
      row(w, html, label, b);
      double pc;
      char cur[4];
      if (!(content & kNoCosts) &&
          costs::periodCost(e.point.id, valueOf(v) - base->v, static_cast<time_t>(base->utc_ms / 1000),
                            static_cast<time_t>(c.now_utc / 1000), pc, cur)) {
        fmtMoney(pc, cur, b, sizeof(b));
        snprintf(label, sizeof(label), "Kosten seit %s", t);
        row(w, html, label, b);
      }
    }
  }
  // costs of the billing year (D64), only with a tariff and a known date
  if (!(content & kNoCosts) && kind <= Kind::Monthly && g_s->cost_ok[i] && g_s->cost[i].time_ok) {
    const costs::Summary& cs = g_s->cost[i];
    char label[64];
    if (kind == Kind::Monthly && isfinite(cs.prev_month)) {
      fmtMoney(cs.prev_month, cs.currency, b, sizeof(b));
      row(w, html, "Kosten Vormonat", b);
    }
    if (isfinite(cs.year_cost)) {
      char d[11];
      costs::dateOf(cs.year_start, d);
      snprintf(label, sizeof(label), "Kosten seit %.2s.%.2s.%.4s", d + 8, d + 5, d);
      fmtMoney(cs.year_cost, cs.currency, b, sizeof(b));
      if (cs.method && !strcmp(cs.method, "partial")) strlcat(b, " (nur aufgezeichnete Tage)", sizeof(b));
      row(w, html, label, b);
    }
    if (isfinite(cs.forecast)) {
      fmtMoney(cs.forecast, cs.currency, b, sizeof(b));
      row(w, html, "Prognose Abrechnungsjahr", b);
    }
    if (isfinite(cs.balance)) {
      fmtMoney(fabs(cs.balance), cs.currency, b, sizeof(b));
      row(w, html, cs.balance >= 0 ? "Voraussichtlich Erstattung" : "Voraussichtlich Nachzahlung", b);
    }
    if (cs.note && !strcmp(cs.note, "meter_change"))
      row(w, html, "Hinweis Kosten", "Zählerstand kleiner als zu Beginn des Abrechnungsjahres (Zählerwechsel?)");
  }
  if (content & kReception) {
    if (e.stats.last_ms) {
      fmtAgo(now - e.stats.last_ms, t, sizeof(t));
      snprintf(b, sizeof(b), "%s, %.1f dBm, %lu Telegramme seit Neustart", t, e.stats.last_rssi_x2 / 2.0,
               static_cast<unsigned long>(e.stats.count));
    } else {
      strlcpy(b, "seit dem Neustart nicht empfangen", sizeof(b));
    }
    row(w, html, "Letzter Empfang", b);
  }
  if (html) w.print("</table>\n");

  // daily table from the SD card (weekly / monthly)
  if ((content & kDailyTable) && (kind == Kind::Weekly || kind == Kind::Monthly) && storage::mounted()) {
    const size_t want = kind == Kind::Weekly ? 8 : 32;
    const int n = storage::readDays(e.point.id, g_s->rows, want, 2000);
    if (n > 1) {
      if (html)
        w.print("<table style=\"border-collapse:collapse;font-size:13px;margin-top:8px\"><tr>"
                "<th style=\"text-align:left;padding:2px 12px 2px 0\">Tag</th>"
                "<th style=\"text-align:right;padding:2px 12px\">Zählerstand</th>"
                "<th style=\"text-align:right;padding:2px 0\">Verbrauch</th></tr>\n");
      else
        w.print("  Tag          Zählerstand    Verbrauch\n");
      for (int k = 1; k < n; ++k) {
        const storage::DayRow& r = g_s->rows[k];
        char d[16], lv[24] = "–", cv[24] = "–";
        snprintf(d, sizeof(d), "%02lu.%02lu.%s", static_cast<unsigned long>(r.date % 100),
                 static_cast<unsigned long>(r.date / 100 % 100), r.today ? " (heute)" : "");
        if (r.has_value) {
          fmtNum(r.last, r.decimals, lv, sizeof(lv));
          int p = k - 1;
          while (p >= 0 && !g_s->rows[p].has_value) --p;
          if (p >= 0) fmtNum(r.last - g_s->rows[p].last, r.decimals, cv, sizeof(cv));
        }
        if (html) {
          w.print("<tr><td style=\"padding:2px 12px 2px 0\">");
          w.text(d);
          w.printf("</td><td style=\"text-align:right;padding:2px 12px\">%s</td>"
                   "<td style=\"text-align:right;padding:2px 0\">%s</td></tr>\n", lv, cv);
        } else {
          w.printf("  %-12s %12s %12s\n", d, lv, cv);
        }
      }
      if (html) w.print("</table>\n");
    }
  }
}

void bodyFn(Writer& w, bool html, void* vp) {
  const BodyCtx& c = *static_cast<BodyCtx*>(vp);
  const Item& it = *c.item;
  char t[40];
  if (html)
    w.print("<!doctype html><html><body style=\"font-family:-apple-system,Segoe UI,Roboto,Arial,sans-serif;"
            "color:#1f2430;max-width:640px\">\n<h2 style=\"font-size:18px;margin:0 0 8px\">");
  if (html) w.text(it.subject);
  else w.printf("%s\n", it.subject);
  if (html) w.print("</h2>\n");
  fmtLocal(c.now_utc, t, sizeof(t));
  if (html) w.printf("<p style=\"color:#666;margin:0 0 12px\">Erstellt am %s</p>\n", t);
  else w.printf("Erstellt am %s\n", t);
  if (it.text[0]) {
    if (html) {
      w.print("<p style=\"padding:10px 12px;background:#fff4e5;border-left:4px solid #f59e0b\">");
      w.text(it.text);
      w.print("</p>\n");
    } else {
      w.printf("\n%s\n", it.text);
    }
  }
  if (it.kind == Kind::Test) {
    const char* m = "Diese Testnachricht bestätigt, dass wMBusScope über den eingestellten Server senden kann.";
    if (html) {
      w.print("<p>");
      w.text(m);
      w.print("</p>\n");
    } else {
      w.printf("\n%s\n", m);
    }
  }
  if (it.preview) {
    const char* m = "Vorschau, manuell ausgelöst: Die Bezugswerte der regulären Berichte bleiben unverändert.";
    if (html) {
      w.print("<p style=\"color:#666\">");
      w.text(m);
      w.print("</p>\n");
    } else {
      w.printf("%s\n", m);
    }
  }
  for (size_t i = 0; i < c.n; ++i) meterSection(w, html, c, i);
  if (c.n == 0) {
    if (html) w.print("<p>Keine eigenen Zähler eingetragen.</p>\n");
    else w.print("\nKeine eigenen Zähler eingetragen.\n");
  }
  if ((c.cfg->content & kSystem) && it.kind != Kind::Test) {
    char b[64];
    if (html) w.print("<h3 style=\"margin:18px 0 6px;font-size:15px\">System</h3><table style=\"border-collapse:collapse;font-size:14px\">\n");
    else w.print("\nSystem\n");
    row(w, html, "Firmware", MS_FW_VERSION);
    const uint32_t up = nowMs() / 1000;
    snprintf(b, sizeof(b), "%lu d %02lu:%02lu h", static_cast<unsigned long>(up / 86400),
             static_cast<unsigned long>(up / 3600 % 24), static_cast<unsigned long>(up / 60 % 60));
    row(w, html, "Laufzeit", b);
    snprintf(b, sizeof(b), "%d dBm", WiFi.RSSI());
    row(w, html, "WLAN", b);
    row(w, html, "MQTT", mqtt::stateString());
    const char* sd = storage::stateString();
    if (storage::mounted()) {
      snprintf(b, sizeof(b), "eingebunden, %lu MB frei", static_cast<unsigned long>(storage::freeBytes() >> 20));
      sd = b;
    }
    row(w, html, strcmp(storage::medium(), "flash") ? "SD-Karte" : "Aufzeichnung (Flash)", sd);
    if (html) w.print("</table>\n");
  }
  const IPAddress ip = WiFi.localIP();
  if (html)
    w.printf("<p style=\"color:#888;font-size:12px;margin-top:20px\">Gesendet von wMBusScope (%s). "
             "Einstellungen: <a href=\"http://%s/#/mail\">http://%s/#/mail</a></p></body></html>\n",
             WiFi.getHostname() ? WiFi.getHostname() : "wmbusscope", ip.toString().c_str(), ip.toString().c_str());
  else
    w.printf("\n--\nGesendet von wMBusScope. Einstellungen: http://%s/#/mail\n", ip.toString().c_str());
}

// ---- sending --------------------------------------------------------------------------------------
void sendNowSync() {
  {
  Config& cfg = *g_tx_cfg;
  ScratchUse scratch;
  BodyCtx ctx;
  ctx.item = &g_tx_item;
  ctx.cfg = &cfg;
  ctx.n = scratch.ok ? scanner::metersSnapshot(g_s->snap.get(), scanner::metersCapacity()) : 0;
  ctx.now_utc = static_cast<int64_t>(time(nullptr)) * 1000;
  // costs before the SMTP session: reads the daily files, no file access while sending
  const bool want_costs = !(cfg.content & kNoCosts) && g_tx_item.kind <= Kind::Monthly;
  for (size_t i = 0; i < ctx.n; ++i) {
    const scanner::ValueSnapshot& v = g_s->snap[i].stats.value;
    g_s->cost_ok[i] = want_costs && costs::summarize(g_s->snap[i].point.id, v.has_value ? valueOf(v) : NAN, g_s->cost[i]);
  }
  SmtpParams p = {};
  p.host = cfg.host;
  p.port = cfg.port;
  p.security = static_cast<Security>(cfg.security);
  p.verify = cfg.verify;
  p.user = cfg.user;
  p.pass = cfg.pass;
  p.from = cfg.from;
  p.from_name = cfg.from_name;
  char buf[161];
  p.n_to = splitRecipients(cfg.to, buf, sizeof(buf), p.to, 3);
  p.helo = WiFi.getHostname();
  if (!scratch.ok) {
    g_tx_res = SmtpResult{};
    g_tx_res.code = "low_memory";
    strlcpy(g_tx_res.detail, "mail content buffer", sizeof(g_tx_res.detail));
  } else {
    smtpSend(p, g_tx_item.subject, bodyFn, &ctx, g_tx_res);
  }
  memset(cfg.pass, 0, sizeof(cfg.pass));
  delete g_tx_cfg;
  g_tx_cfg = nullptr;
  }
  g_tx_done = true;
}

bool startSend(const Item& it) {
  Config* c = new (std::nothrow) Config();
  if (!c) return false;
  {
    Lock l;
    *c = g_cfg;
    if (it.kind == Kind::Test && g_test_cfg) {
      *c = *g_test_cfg;
      memset(g_test_cfg->pass, 0, sizeof(g_test_cfg->pass));
      delete g_test_cfg;
      g_test_cfg = nullptr;
    }
  }
  if (!c->host[0] || !c->from[0] || !c->to[0]) {
    memset(c->pass, 0, sizeof(c->pass));
    delete c;
    return false;
  }
  g_tx_item = it;
  g_tx_cfg = c;
  g_tx_done = false;
  g_tx_busy = true;  // web UI pauses meanwhile (memory for TLS), see busy()
  sendNowSync();
  return true;
}

JobState* jobFor(uint32_t id) {
  for (auto& j : g_jobs)
    if (j.id == id) return &j;
  return nullptr;
}

void addLog(const Item& it, const SmtpResult& r, bool final_attempt) {
  LogEntry& e = g_log[g_log_head];
  e = LogEntry{};
  e.utc_ms = net::timeSynced() ? static_cast<int64_t>(time(nullptr)) * 1000 : 0;
  e.job_id = it.job_id;
  e.kind = it.kind;
  e.ok = r.ok;
  e.final_attempt = final_attempt;
  e.code = r.code;
  strlcpy(e.detail, r.detail, sizeof(e.detail));
  strlcpy(e.subject, it.subject, sizeof(e.subject));
  g_log_head = (g_log_head + 1) % kLog;
  if (g_log_n < kLog) g_log_n++;
}

void storeBaselines(Kind k) {
  ScratchUse scratch;
  if (!scratch.ok) return;
  const size_t n = scanner::metersSnapshot(g_s->snap.get(), scanner::metersCapacity());
  const size_t kind = static_cast<uint8_t>(k);
  const int64_t now = static_cast<int64_t>(time(nullptr)) * 1000;
  for (size_t i = 0; i < n; ++i) {  // built aside: the old references are still needed
    Base& b = g_s->base[i];
    b = Base{};
    if (g_s->snap[i].stats.value.has_value) {
      strlcpy(b.id, g_s->snap[i].point.id, sizeof(b.id));
      strlcpy(b.unit, g_s->snap[i].stats.value.unit, sizeof(b.unit));
      b.dec = decOf(g_s->snap[i].stats.value);
      b.v = valueOf(g_s->snap[i].stats.value);
      b.utc_ms = now;
    } else {  // keep an older reference of this meter if it has no value right now
      for (size_t j = 0; j < baseCount(); ++j)
        if (!strcmp(baseAt(kind, j).id, g_s->snap[i].point.id)) b = baseAt(kind, j);
    }
  }
  for (size_t i = 0; i < baseCount(); ++i) baseAt(kind, i) = i < n ? g_s->base[i] : Base{};
}

void finishSend() {
  const SmtpResult r = g_tx_res;
  const Item it = g_tx_item;
  g_tx_busy = false;
  bool final_attempt = r.ok;
  Lock l;
  Item* q = nullptr;
  for (auto& x : g_q)
    if (x.used && x.job_id == it.job_id && x.kind == it.kind && !strcmp(x.subject, it.subject)) q = &x;
  if (r.ok) {
    g_sent++;
    g_last_error = nullptr;
    g_p.sent_total++;
    if (it.kind <= Kind::Monthly && !it.preview) {
      g_p.last_key[static_cast<uint8_t>(it.kind)] = it.key;
      storeBaselines(it.kind);
      savePersist();
    }
    if (q) q->used = false;
  } else {
    g_failed++;
    g_last_error = r.code;
    // configuration/authentication problems are not retried; network ones are
    const bool retry = it.kind != Kind::Test && !it.preview && r.code &&
                       (!strcmp(r.code, "low_memory") || !strcmp(r.code, "dns_failed") ||
                        !strcmp(r.code, "connect_failed") || !strcmp(r.code, "connect_timeout") ||
                        !strcmp(r.code, "timeout") || !strcmp(r.code, "connection_lost") ||
                        !strcmp(r.code, "no_network") || !strcmp(r.code, "tls_failed"));
    if (q && retry && q->attempts + 1 < kMaxAttempts) {
      q->next_ms = nowMs() + kRetryMs[q->attempts < 3 ? q->attempts : 2];
      q->attempts++;
    } else {
      final_attempt = true;
      if (q) q->used = false;
      if (it.kind <= Kind::Monthly && !it.preview) {  // give up for this period
        g_p.last_key[static_cast<uint8_t>(it.kind)] = it.key;
        savePersist();
      }
    }
    api::serialLog("warn", "mail: sending failed (%s)", r.code ? r.code : "?");
  }
  addLog(it, r, final_attempt);
  if (JobState* j = jobFor(it.job_id)) {
    if (final_attempt) {
      j->phase = 3;
      j->ok = r.ok;
      j->code = r.code;
      strlcpy(j->detail, r.detail, sizeof(j->detail));
      j->duration_ms = r.duration_ms;
    }
  }
}

bool enqueue(Kind k, bool preview, uint32_t key, const char* subject, const char* text, uint32_t job_id) {
  for (auto& x : g_q) {
    if (x.used && x.kind == k && k != Kind::Alert && x.preview == preview && k != Kind::Test) return true;  // already queued
  }
  for (auto& x : g_q) {
    if (x.used) continue;
    x = Item{};
    x.used = true;
    x.kind = k;
    x.preview = preview;
    x.key = key;
    x.job_id = job_id;
    x.next_ms = nowMs();
    strlcpy(x.subject, subject, sizeof(x.subject));
    if (text) strlcpy(x.text, text, sizeof(x.text));
    return true;
  }
  return false;  // queue full
}

void reportSubject(Kind k, const struct tm& t, char* out, size_t cap) {
  static const char* const mon[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli",
                                     "August", "September", "Oktober", "November", "Dezember"};
  switch (k) {
    case Kind::Daily:
      snprintf(out, cap, "wMBusScope Tagesbericht %02d.%02d.%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
      break;
    case Kind::Weekly: {
      char w[4];
      strftime(w, sizeof(w), "%V", &t);
      snprintf(out, cap, "wMBusScope Wochenbericht KW %s/%04d", w, t.tm_year + 1900);
      break;
    }
    case Kind::Monthly: {
      // the report at the start of a month covers the previous month
      const int m = t.tm_mday <= 7 ? (t.tm_mon + 11) % 12 : t.tm_mon;
      const int y = (t.tm_mday <= 7 && t.tm_mon == 0) ? t.tm_year + 1899 : t.tm_year + 1900;
      snprintf(out, cap, "wMBusScope Monatsbericht %s %04d", mon[m], y);
      break;
    }
    default:
      snprintf(out, cap, "wMBusScope");
  }
}

// ---- scheduler ------------------------------------------------------------------------------------
void schedule(const Config& c) {
  struct tm t;
  if (!net::localTime(t)) return;
  const uint32_t key = static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
  const uint16_t mins = static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min);
  const int dow = t.tm_wday == 0 ? 7 : t.tm_wday;
  auto due = [&](bool on, uint16_t at, Kind k) {
    return on && mins >= at && mins < at + kReportWindowMin && g_p.last_key[static_cast<uint8_t>(k)] != key;
  };
  char subj[100];
  Lock l;
  if (due(c.daily, c.daily_min, Kind::Daily)) {
    reportSubject(Kind::Daily, t, subj, sizeof(subj));
    enqueue(Kind::Daily, false, key, subj, nullptr, 0);
  }
  if (due(c.weekly && dow == c.weekly_day, c.weekly_min, Kind::Weekly)) {
    reportSubject(Kind::Weekly, t, subj, sizeof(subj));
    enqueue(Kind::Weekly, false, key, subj, nullptr, 0);
  }
  if (due(c.monthly && t.tm_mday == c.monthly_day, c.monthly_min, Kind::Monthly)) {
    reportSubject(Kind::Monthly, t, subj, sizeof(subj));
    enqueue(Kind::Monthly, false, key, subj, nullptr, 0);
  }
}

MeterAlert* alertFor(const char* id) {
  for (auto& a : g_ma)
    if (a.id[0] && !strcmp(a.id, id)) return &a;
  for (auto& a : g_ma)
    if (!a.id[0]) {
      a = MeterAlert{};
      strlcpy(a.id, id, sizeof(a.id));
      a.observe_ms = a.quiet_ok_ms = a.last_change_ms = nowMs();
      return &a;
    }
  return nullptr;
}

void raiseAlert(const Config& c, MeterAlert* a, AlertType type, bool cond, const char* subject, const char* text) {
  const uint32_t now = nowMs();
  if (!cond) {
    if (a) a->active[type] = false;
    return;
  }
  const uint32_t repeat = static_cast<uint32_t>(c.repeat_h) * 3600000UL;
  if (a && a->active[type] && now - a->last_ms[type] < repeat) return;
  Lock l;
  if (enqueue(Kind::Alert, false, 0, subject, text, 0) && a) {
    a->active[type] = true;
    a->last_ms[type] = now;
  }
}

void checkAlerts(const Config& c) {
  ScratchUse scratch;
  if (!scratch.ok) return;
  const uint32_t now = nowMs();
  const size_t n = scanner::metersSnapshot(g_s->snap.get(), scanner::metersCapacity());
  // forget meters no longer on the whitelist
  for (auto& a : g_ma) {
    bool found = false;
    for (size_t i = 0; i < n; ++i) found = found || (a.id[0] && !strcmp(a.id, g_s->snap[i].point.id));
    if (!found) a = MeterAlert{};
  }
  uint32_t today = 0;
  struct tm t;
  if (net::localTime(t)) today = static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
  char subj[100], text[240];
  for (size_t i = 0; i < n; ++i) {
    const scanner::MeterEntry& e = g_s->snap[i];
    MeterAlert* a = alertFor(e.point.id);
    if (!a) continue;
    const char* name = e.cfg.name[0] ? e.cfg.name : e.cfg.id;
    // reading bookkeeping for limit / leak
    const scanner::ValueSnapshot& v = e.stats.value;
    if (e.stats.updates != a->seen_updates && v.has_value && !v.restored && v.at_ms) {
      a->seen_updates = e.stats.updates;
      const double x = valueOf(v);
      if (today && a->day_date != today) {  // new local day: previous reading is the reference
        a->day_ref = a->has_last ? a->last_v : x;
        a->day_ref_ok = true;
        a->day_date = today;
      }
      if (a->has_last && x != a->last_v) {
        if (v.at_ms - a->last_change_ms >= 3600000UL) a->quiet_ok_ms = v.at_ms;  // a whole hour without consumption
        a->last_change_ms = v.at_ms;
      } else if (a->has_last && v.at_ms - a->last_change_ms >= 3600000UL) {
        a->quiet_ok_ms = v.at_ms;
      }
      a->last_v = x;
      a->has_last = true;
    }
    // 1) not received
    const uint32_t silent_ms = static_cast<uint32_t>(c.silent_h) * 3600000UL;
    const uint32_t since = e.stats.last_ms ? now - e.stats.last_ms : now;
    snprintf(subj, sizeof(subj), "wMBusScope Warnung: %s seit %u h nicht empfangen", name, c.silent_h);
    snprintf(text, sizeof(text),
             "Vom Zähler %s (%s) ist seit mehr als %u Stunden kein Telegramm angekommen. Mögliche Ursachen: "
             "Antenne/Standort, Funkprofil, Zähler sendet nicht mehr.",
             name, e.cfg.id, c.silent_h);
    raiseAlert(c, a, kSilent, c.a_silent && since >= silent_ms, subj, text);
    // 2) status flags (battery / errors)
    bool st_bad = false;
    const char* st_text = "ok";
    char st_src[40] = "";
    if (scanner::metersExtras(e.cfg.id, g_s->xs)) {
      const scanner::ExtrasSnapshot& x = g_s->xs;
      const uint8_t st = x.has_status ? x.status : 0;
      st_bad = (st & 0x1C) != 0 || (st & 0x03) >= 2 || scanner::batteryWarning(x);
      st_text = statusText(x);
      if (x.has_status) snprintf(st_src, sizeof(st_src), " (Statusbyte 0x%02X)", st);
      if (x.battery_known && x.battery_low) strlcat(st_src, " (Herstellerstatus)", sizeof(st_src));
    }
    snprintf(subj, sizeof(subj), "wMBusScope Warnung: %s meldet %s", name, st_text);
    snprintf(text, sizeof(text), "Der Zähler %s (%s) meldet: %s%s.", name, e.cfg.id, st_text, st_src);
    raiseAlert(c, a, kStatus, c.a_status && st_bad, subj, text);
    // 3) daily consumption above the limit (once per day)
    if (c.a_limit && today && a->day_ref_ok && a->has_last && a->day_date == today && a->limit_sent_date != today) {
      const double used = a->last_v - a->day_ref;
      if (used > c.limit) {
        char u[24], l[24];
        const uint8_t dec = decOf(v);
        fmtNum(used, dec, u, sizeof(u));
        fmtNum(c.limit, dec, l, sizeof(l));
        snprintf(subj, sizeof(subj), "wMBusScope Warnung: hoher Verbrauch %s", name);
        snprintf(text, sizeof(text), "Der Verbrauch von %s (%s) liegt heute bei %s %s und damit über der Grenze von %s %s.",
                 name, e.cfg.id, u, unitDisplay(v.unit), l, unitDisplay(v.unit));
        Lock lk;
        if (enqueue(Kind::Alert, false, 0, subj, text, 0)) a->limit_sent_date = today;
      }
    }
    // 4) possible leak: no hour without consumption within 24 h of observation
    const bool leak = a->has_last && now - a->observe_ms >= 86400000UL && now - a->quiet_ok_ms >= 86400000UL &&
                      e.stats.last_ms && now - e.stats.last_ms < 3600000UL;
    snprintf(subj, sizeof(subj), "wMBusScope Warnung: Dauerverbrauch bei %s", name);
    snprintf(text, sizeof(text),
             "Beim Zähler %s (%s) gab es in den letzten 24 Stunden keine einzige Stunde ohne Verbrauch. "
             "Das kann auf ein Leck oder einen tropfenden Hahn hindeuten.",
             name, e.cfg.id);
    raiseAlert(c, a, kLeak, c.a_leak && leak, subj, text);
  }
  // SD card
  const char* why = nullptr;
  const bool sd_bad = c.a_sd && storage::problem(&why);
  if (!sd_bad) {
    g_sd_active = false;
  } else if (!g_sd_active || now - g_sd_last_ms >= static_cast<uint32_t>(c.repeat_h) * 3600000UL) {
    snprintf(text, sizeof(text), "%s. Die Aufzeichnung der Telegramme auf der SD-Karte ist unterbrochen; der Funkempfang läuft weiter.",
             why ? why : "SD-Karte");
    Lock l;
    if (enqueue(Kind::Alert, false, 0, "wMBusScope Warnung: SD-Karte", text, 0)) {
      g_sd_active = true;
      g_sd_last_ms = now;
    }
  }
  // unexpected restart
  if (g_restart_pending && c.a_restart) {
    snprintf(text, sizeof(text), "wMBusScope wurde unerwartet neu gestartet (Grund: %s). Der Empfang läuft wieder.",
             g_restart_reason ? g_restart_reason : "?");
    Lock l;
    if (enqueue(Kind::Alert, false, 0, "wMBusScope Hinweis: unerwarteter Neustart", text, 0)) g_restart_pending = false;
  } else if (!c.a_restart) {
    g_restart_pending = false;
  }
}

uint32_t g_last_alerts = 0, g_last_tick = 0;
bool g_started = false;

void tick() {
  uint32_t& last_alerts = g_last_alerts;
  {
    if (g_tx_busy) {
      if (g_tx_done) finishSend();
      return;
    }
    Config c;
    {
      Lock l;
      c = g_cfg;
    }
    const bool ready = net::staConnected() && net::timeSynced();
    if (c.enabled && ready) {
      schedule(c);
      const uint32_t now = nowMs();
      // alerts once per minute, not in the first 2 minutes after boot
      if (now > 120000 && now - last_alerts >= 60000) {
        last_alerts = now;
        checkAlerts(c);
      }
    }
    memset(c.pass, 0, sizeof(c.pass));
    // next item: tests run even when e-mail is disabled
    Item next;
    bool have = false;
    {
      Lock l;
      for (auto& x : g_q) {
        if (!x.used || static_cast<int32_t>(nowMs() - x.next_ms) < 0) continue;
        if (!c.enabled && x.kind != Kind::Test && !x.preview) {
          x.used = false;  // disabled: drop scheduled mails
          continue;
        }
        next = x;
        have = true;
        if (JobState* j = jobFor(x.job_id)) j->phase = 2;
        break;
      }
    }
    if (!have) return;
    if (!net::staConnected()) {
      g_tx_res = SmtpResult{};
      g_tx_res.code = "no_network";
      strlcpy(g_tx_res.detail, "no WLAN connection", sizeof(g_tx_res.detail));
      g_tx_item = next;
      g_tx_busy = true;
      g_tx_done = true;
      finishSend();
      return;
    }
    if (!startSend(next)) {
      g_tx_res = SmtpResult{};
      g_tx_res.code = "not_configured";
      strlcpy(g_tx_res.detail, "server, sender or recipient missing, or task start failed", sizeof(g_tx_res.detail));
      g_tx_item = next;
      g_tx_busy = true;
      g_tx_done = true;
      finishSend();
    } else if (g_tx_done) {
      finishSend();
    }
  }
}

uint32_t newJob() {
  // reuse the older slot
  JobState* s = &g_jobs[0];
  for (auto& j : g_jobs)
    if (j.id < s->id) s = &j;
  *s = JobState{};
  s->id = kJobBase + ++g_job_seq;
  s->phase = 1;
  return s->id;
}

}  // namespace

// ---------------------------------------------------------------------------
void begin() {
  core::lazyMutex(g_mux);  // may already exist: a command can arrive first
  g_mas.reset(new (std::nothrow) MeterAlert[scanner::metersCapacity()]);
  if (scanner::metersCapacity() > scanner::kMetersPerBlock) g_p2 = new (std::nothrow) Persist2;
  {
    Lock l;
    loadConfig(g_cfg);
  }
  const esp_reset_reason_t rr = esp_reset_reason();
  if (rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT ||
      rr == ESP_RST_BROWNOUT) {
    g_restart_pending = true;
    g_restart_reason = core::resetReasonString();
  }
  g_started = true;  // work happens in loopOnce() (Arduino loop task, priority 1)
}

void loopOnce() {
  if (!g_started) return;
  if (ota_online::busy()) return;  // one TLS session at a time (heap); mails wait a few seconds
  const uint32_t now = nowMs();
  if (now - g_last_tick < 2000) return;
  g_last_tick = now;
  tick();
}

bool busy() { return g_tx_busy; }

bool enabled() {
  Lock l;
  return g_cfg.enabled;
}

bool usesTls() {
  Lock l;
  return g_cfg.security != static_cast<uint8_t>(Security::None);
}

const char* stateString() {
  bool en;
  {
    Lock l;
    en = g_cfg.enabled;
  }
  if (g_tx_busy) return "sending";
  if (!en) return "disabled";
  return g_last_error ? "error" : "idle";
}

void fillStatus(JsonObject o) {
  Config c;
  {
    Lock l;
    c = g_cfg;
  }
  char t[8];
  o["enabled"] = c.enabled;
  o["host"] = c.host;
  o["port"] = c.port;
  o["security"] = securityStr(c.security);
  o["tls_built"] = MS_FEATURE_TLS != 0;
  o["verify_certificate"] = c.verify;
  o["username"] = c.user;
  o["password_set"] = c.pass[0] != 0;  // never the password itself
  o["from"] = c.from;
  o["from_name"] = c.from_name;
  o["recipients"] = c.to;
  o["daily_enabled"] = c.daily;
  fmtTime(c.daily_min, t, sizeof(t));
  o["daily_time"] = t;
  o["weekly_enabled"] = c.weekly;
  o["weekly_day"] = c.weekly_day;
  fmtTime(c.weekly_min, t, sizeof(t));
  o["weekly_time"] = t;
  o["monthly_enabled"] = c.monthly;
  o["monthly_day"] = c.monthly_day;
  fmtTime(c.monthly_min, t, sizeof(t));
  o["monthly_time"] = t;
  o["content_readings"] = (c.content & kReadings) != 0;
  o["content_consumption"] = (c.content & kConsumption) != 0;
  o["content_daily_table"] = (c.content & kDailyTable) != 0;
  o["content_reception"] = (c.content & kReception) != 0;
  o["content_system"] = (c.content & kSystem) != 0;
  o["content_costs"] = (c.content & kNoCosts) == 0;
  o["alert_silent"] = c.a_silent;
  o["alert_silent_hours"] = c.silent_h;
  o["alert_status"] = c.a_status;
  o["alert_limit"] = c.a_limit;
  o["alert_limit_value"] = c.limit;
  o["alert_leak"] = c.a_leak;
  o["alert_sd"] = c.a_sd;
  o["alert_restart"] = c.a_restart;
  o["alert_repeat_hours"] = c.repeat_h;
  memset(c.pass, 0, sizeof(c.pass));

  JsonObject s = o["state"].to<JsonObject>();
  s["status"] = stateString();
  s["last_error"] = g_last_error;
  s["sent"] = g_sent;
  s["failed"] = g_failed;
  s["time_synced"] = net::timeSynced();
  Lock l;
  s["sent_total"] = g_p.sent_total;
  JsonObject lk = s["last_report_date"].to<JsonObject>();
  for (uint8_t k = 0; k < 3; ++k) {
    char d[16] = "";
    if (g_p.last_key[k])
      snprintf(d, sizeof(d), "%04lu-%02lu-%02lu", static_cast<unsigned long>(g_p.last_key[k] / 10000),
               static_cast<unsigned long>(g_p.last_key[k] / 100 % 100), static_cast<unsigned long>(g_p.last_key[k] % 100));
    if (d[0]) lk[kindKey(static_cast<Kind>(k))] = d;
    else lk[kindKey(static_cast<Kind>(k))] = nullptr;
  }
  size_t queued = 0;
  for (const auto& x : g_q) queued += x.used;
  s["queued"] = queued;
  JsonArray lg = o["log"].to<JsonArray>();
  for (size_t i = 0; i < g_log_n; ++i) {
    const LogEntry& e = g_log[(g_log_head + kLog - 1 - i) % kLog];  // newest first
    JsonObject x = lg.add<JsonObject>();
    if (e.utc_ms > 0) {
      char ts[24];
      const time_t sec = static_cast<time_t>(e.utc_ms / 1000);
      struct tm g;
      gmtime_r(&sec, &g);
      strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &g);
      x["at_utc"] = ts;
    } else {
      x["at_utc"] = nullptr;
    }
    x["type"] = kindKey(e.kind);
    x["subject"] = static_cast<const char*>(e.subject);
    x["ok"] = e.ok;
    x["code"] = static_cast<const char*>(e.code);
    x["detail"] = static_cast<const char*>(e.detail);
    if (!e.ok) x["final"] = e.final_attempt;
  }
}

void fillBackup(JsonObject o, bool secrets) {
  fillStatus(o);
  o.remove("state");
  o.remove("log");
  o.remove("tls_built");
  Lock l;
  if (secrets && g_cfg.pass[0]) o["password"] = static_cast<const char*>(g_cfg.pass);  // copied
}

Result applyConfig(JsonObjectConst in) {
  Config base, cand;
  {
    Lock l;
    base = g_cfg;
  }
  Result r = buildCandidate(in, base, cand);
  memset(base.pass, 0, sizeof(base.pass));
  if (r.code) {
    memset(cand.pass, 0, sizeof(cand.pass));
    return r;
  }
  const bool ok = saveConfig(cand);
  {
    Lock l;
    if (ok) g_cfg = cand;
  }
  memset(cand.pass, 0, sizeof(cand.pass));
  if (!ok) return {"storage_error", "NVS write failed"};
  return {};
}

uint32_t startTest(JsonObjectConst in, Result& r) {
  Config base, cand;
  {
    Lock l;
    base = g_cfg;
  }
  r = buildCandidate(in, base, cand);
  memset(base.pass, 0, sizeof(base.pass));
  if (!r.code && (!cand.host[0] || !cand.from[0] || !cand.to[0]))
    r = {"invalid_argument", "server, sender address and at least one recipient are required"};
  if (r.code) {
    memset(cand.pass, 0, sizeof(cand.pass));
    return 0;
  }
  Lock l;
  for (const auto& x : g_q)
    if (x.used && x.kind == Kind::Test) {
      memset(cand.pass, 0, sizeof(cand.pass));
      r = {"busy", "a test mail is already pending"};
      return 0;
    }
  delete g_test_cfg;
  g_test_cfg = new (std::nothrow) Config(cand);
  memset(cand.pass, 0, sizeof(cand.pass));
  if (!g_test_cfg) {
    r = {"low_memory", "not enough memory, retry"};
    return 0;
  }
  const uint32_t id = newJob();
  if (!enqueue(Kind::Test, false, 0, "wMBusScope Testnachricht", nullptr, id)) {
    memset(g_test_cfg->pass, 0, sizeof(g_test_cfg->pass));
    delete g_test_cfg;
    g_test_cfg = nullptr;
    r = {"busy", "mail queue full, retry later"};
    return 0;
  }
  return id;
}

uint32_t sendNow(const char* report, Result& r) {
  Kind k;
  if (report && !strcmp(report, "daily")) k = Kind::Daily;
  else if (report && !strcmp(report, "weekly")) k = Kind::Weekly;
  else if (report && !strcmp(report, "monthly")) k = Kind::Monthly;
  else {
    r = {"invalid_argument", "report: daily|weekly|monthly"};
    return 0;
  }
  struct tm t;
  if (!net::localTime(t)) {
    r = {"unavailable", "no NTP time yet"};
    return 0;
  }
  char subj[100];
  reportSubject(k, t, subj, sizeof(subj));
  strlcat(subj, " (Vorschau)", sizeof(subj));
  Lock l;
  if (!g_cfg.host[0] || !g_cfg.from[0] || !g_cfg.to[0]) {
    r = {"invalid_argument", "save server, sender and recipient first"};
    return 0;
  }
  for (const auto& x : g_q)
    if (x.used && x.kind == k && x.preview) {
      r = {"busy", "this preview is already queued"};
      return 0;
    }
  const uint32_t id = newJob();
  if (!enqueue(k, true, 0, subj, nullptr, id)) {
    r = {"busy", "mail queue full, retry later"};
    return 0;
  }
  return id;
}

bool fillJob(uint32_t id, JsonObject o) {
  Lock l;
  const JobState* j = nullptr;
  for (const auto& x : g_jobs)
    if (x.id == id && id) j = &x;
  if (!j) return false;
  o["id"] = id;
  o["type"] = "mail";
  o["state"] = j->phase == 3 ? "done" : (j->phase == 2 ? "running" : "queued");
  if (j->phase == 3) {
    JsonObject res = o["result"].to<JsonObject>();
    res["ok"] = j->ok;
    res["code"] = static_cast<const char*>(j->code);
    res["message"] = static_cast<const char*>(j->detail);
    res["duration_ms"] = j->duration_ms;
  }
  return true;
}

}  // namespace mail
