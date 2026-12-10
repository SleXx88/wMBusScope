#include "ota_online.h"
#include "fw_version.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>
#include <memory>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "api/serial_api.h"
#include "app_context.h"
#include "core/ota.h"
#include "core/resource_plan.h"
#include "core/tls_conn.h"
#include "fw_features.h"
#include "mail/mail_service.h"
#include "network/net_manager.h"

namespace ota_online {

namespace {

constexpr uint32_t kCheckEveryMs = 12UL * 3600 * 1000;
constexpr uint32_t kCheckJitterMs = 30UL * 60 * 1000;
constexpr uint32_t kRetryAfterErrorMs = 60UL * 60 * 1000;
constexpr uint32_t kFirstCheckMinMs = 2UL * 60 * 1000;   // after the WLAN connects
constexpr uint32_t kFirstCheckSpanMs = 8UL * 60 * 1000;
constexpr size_t kMaxInfoBytes = 8 * 1024;               // update.json (13 boards: 2.6 KB)
// A TLS session takes ~45 KB internal RAM in bursts (16 KB in + 16 KB out
// buffer + handshake). Below these limits the device does not even try: on a
// classic ESP32 without PSRAM and 49 KB free the handshake left 304 bytes
// (2026-12-09). The web interface then loads the update through the browser.
constexpr uint32_t kTlsMinFree = 64 * 1024;
constexpr uint32_t kTlsMinBlock = 20 * 1024;

enum class Job : uint8_t { None, Check, Install };
enum class Res : uint8_t { None, UpToDate, Available, BetaOnly, NoBuild };

const char* toString(Res r) {
  switch (r) {
    case Res::UpToDate: return "up_to_date";
    case Res::Available: return "available";
    case Res::BetaOnly: return "beta_only";
    case Res::NoBuild: return "no_build";
    default: return nullptr;
  }
}

struct Settings {
  bool check = true;
  bool beta = false;
  bool auto_install = false;
  uint8_t hour = 3;
};

SemaphoreHandle_t g_mtx = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(g_mtx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mtx); }
};

Settings g_set;
volatile bool g_busy = false;           // a check or download runs (in the loop task)
volatile Job g_running = Job::None;
volatile Job g_request = Job::None;     // from the API / MQTT, started by loopOnce()
volatile bool g_downloading = false;
uint32_t g_gen = 1;

// Newest release as read from update.json (kept after a later failed check).
bool g_have_info = false;
bool g_have_build = false;
char g_latest[32] = "";
bool g_latest_pre = false;
char g_release_url[96] = "";
char g_file[96] = "";
uint32_t g_size = 0;
uint8_t g_sha[32] = {};

bool g_checked = false;
uint32_t g_checked_ms = 0;
char g_error[160] = "";                 // last check or install attempt, "" = ok
const char* g_error_job = nullptr;      // "check" | "install"

uint32_t g_next_check_ms = 0;
bool g_next_set = false;
bool g_net_was_up = false;
char g_auto_ver[32] = "";               // automatic install tried for this version ...
int g_auto_yday = -1;                   // ... on this day

int g_owner_tag;  // identifies our download to the ota module

Res evaluateLocked() {
  if (!g_have_info) return Res::None;
  if (!g_have_build) return Res::NoBuild;
  if (compareVersions(g_latest, MS_FW_VERSION) <= 0) return Res::UpToDate;
  if (g_latest_pre && !g_set.beta) return Res::BetaOnly;
  return Res::Available;
}

void bumpLocked() { ++g_gen; }

void setErrorLocked(const char* job, const char* msg) {
  strlcpy(g_error, msg ? msg : "", sizeof(g_error));
  g_error_job = msg && msg[0] ? job : nullptr;
  bumpLocked();
}

// ---- settings -------------------------------------------------------------------

void loadSettings() {
  Preferences p;
  g_set = Settings{};
  g_set.beta = strchr(MS_FW_VERSION, '-') != nullptr;  // a beta firmware follows betas by default
  if (!p.begin("ms_upd", true)) return;
  g_set.check = p.getBool("chk", g_set.check);
  g_set.beta = p.getBool("beta", g_set.beta);
  g_set.auto_install = p.getBool("auto", g_set.auto_install);
  const uint8_t h = p.getUChar("hour", g_set.hour);
  g_set.hour = h < 24 ? h : 3;
  p.end();
}

bool saveSettings(const Settings& s) {
  Preferences p;
  if (!p.begin("ms_upd", false)) return false;
  bool ok = p.putBool("chk", s.check) && p.putBool("beta", s.beta) && p.putBool("auto", s.auto_install) &&
            p.putUChar("hour", s.hour);
  p.end();
  return ok;
}

// ---- HTTP(S) GET ------------------------------------------------------------------

struct Url {
  bool https = true;
  char host[64] = "";
  uint16_t port = 443;
  char path[192] = "";
};

bool parseUrl(const char* u, Url& out) {
  const char* p;
  if (!strncmp(u, "https://", 8)) {
    out.https = true;
    out.port = 443;
    p = u + 8;
  } else if (!strncmp(u, "http://", 7)) {
    out.https = false;
    out.port = 80;
    p = u + 7;
  } else {
    return false;
  }
  const char* slash = strchr(p, '/');
  const char* end = slash ? slash : p + strlen(p);
  const char* colon = static_cast<const char*>(memchr(p, ':', end - p));
  const size_t hl = (colon ? colon : end) - p;
  if (!hl || hl >= sizeof(out.host)) return false;
  memcpy(out.host, p, hl);
  out.host[hl] = 0;
  if (colon) {
    const long port = strtol(colon + 1, nullptr, 10);
    if (port <= 0 || port > 65535) return false;
    out.port = static_cast<uint16_t>(port);
  }
  if (strlcpy(out.path, slash ? slash : "/", sizeof(out.path)) >= sizeof(out.path)) return false;
  return true;
}

using Sink = bool (*)(void* ctx, const uint8_t* d, size_t n, char* msg, size_t mcap);  // false = stop

// Body to sink. Returns false with a German message for the user.
bool httpGet(const char* url, Sink sink, void* ctx, size_t& got, char* msg, size_t mcap) {
  got = 0;
  Url u;
  if (!parseUrl(url, u)) {
    snprintf(msg, mcap, "Ungültige Adresse: %s", url);
    return false;
  }
  std::unique_ptr<tls::Conn> cp(new (std::nothrow) tls::Conn());
  if (!cp) {
    snprintf(msg, mcap, "Zu wenig freier Speicher.");
    return false;
  }
  tls::Conn& c = *cp;
  if (const char* e = c.open(u.host, u.port)) {
    snprintf(msg, mcap, "%s nicht erreichbar (%s). Hat das Gerät Internetzugang?", u.host, e);
    return false;
  }
  if (u.https) {
    char detail[96] = "";
    if (const char* e = c.startTls(u.host, true, detail, sizeof(detail))) {
      if (!strcmp(e, "low_memory"))
        snprintf(msg, mcap, "Zu wenig freier Arbeitsspeicher für HTTPS (%.60s). Das Update aus einer Datei geht weiterhin.",
                 detail);
      else if (!strcmp(e, "certificate_invalid")) snprintf(msg, mcap, "Zertifikat ungültig (%.80s).", detail);
      else snprintf(msg, mcap, "HTTPS-Verbindung fehlgeschlagen (%.20s, %.80s).", e, detail);
      return false;
    }
  }
  // HTTP/1.0: no chunked transfer encoding, the server closes after the body.
  char req[384];
  snprintf(req, sizeof(req),
           "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: wMBusScope/%s\r\nAccept: */*\r\nConnection: close\r\n\r\n",
           u.path, u.host, MS_FW_VERSION);
  if (!c.write(req)) {
    snprintf(msg, mcap, "Anfrage an %s fehlgeschlagen.", u.host);
    return false;
  }
  char line[256];
  if (!c.readLine(line, sizeof(line)) || strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) {
    snprintf(msg, mcap, "Keine gültige Antwort von %s.", u.host);
    return false;
  }
  const int status = atoi(line + 9);
  long clen = -1;
  for (;;) {
    if (!c.readLine(line, sizeof(line))) {
      snprintf(msg, mcap, "Antwort von %s unvollständig.", u.host);
      return false;
    }
    if (!line[0]) break;
    if (!strncasecmp(line, "Content-Length:", 15)) clen = strtol(line + 15, nullptr, 10);
  }
  if (status != 200) {
    if (status == 404) snprintf(msg, mcap, "Datei nicht gefunden (404): %s", url);
    else snprintf(msg, mcap, "Server antwortet mit Status %d.", status);
    return false;
  }
  std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[2048]);
  if (!buf) {
    snprintf(msg, mcap, "Zu wenig freier Speicher.");
    return false;
  }
  for (;;) {
    if (clen >= 0 && got >= static_cast<size_t>(clen)) break;
    const int r = c.readSome(buf.get(), 2048);
    if (r == 0) break;
    if (r < 0) {
      snprintf(msg, mcap, "Download abgebrochen nach %u Bytes (Zeitüberschreitung oder Verbindung getrennt).",
               static_cast<unsigned>(got));
      return false;
    }
    got += static_cast<size_t>(r);
    if (!sink(ctx, buf.get(), static_cast<size_t>(r), msg, mcap)) return false;
    // On a fast network the data never runs out: give lower tasks a moment.
    // (A first version ran in its own task on core 0 and starved the idle
    // task there: task watchdog reset, found on hardware 2026-12-09.)
    vTaskDelay(1);
  }
  if (clen >= 0 && got != static_cast<size_t>(clen)) {
    snprintf(msg, mcap, "Download unvollständig (%u von %ld Bytes).", static_cast<unsigned>(got), clen);
    return false;
  }
  return true;
}

// ---- update.json ------------------------------------------------------------------

struct Collect {
  std::unique_ptr<char[]> buf;  // allocated with the first data, after the TLS handshake
  size_t n = 0;
};

bool collectSink(void* ctx, const uint8_t* d, size_t n, char* msg, size_t mcap) {
  Collect& c = *static_cast<Collect*>(ctx);
  if (!c.buf) {
    c.buf.reset(new (std::nothrow) char[kMaxInfoBytes]);
    if (!c.buf) {
      snprintf(msg, mcap, "Zu wenig freier Speicher.");
      return false;
    }
  }
  if (c.n + n > kMaxInfoBytes) {
    snprintf(msg, mcap, "update.json ist zu groß.");
    return false;
  }
  memcpy(c.buf.get() + c.n, d, n);
  c.n += n;
  return true;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool fetchInfo(char* msg, size_t mcap) {
  Collect col;
  size_t got = 0;
  char url[160];
  snprintf(url, sizeof(url), "%supdate.json", MS_UPDATE_URL);
  if (!httpGet(url, collectSink, &col, got, msg, mcap)) return false;
  if (!col.buf) {
    snprintf(msg, mcap, "update.json ist leer.");
    return false;
  }
  const char* board = ota::boardId();
  JsonDocument filter;
  filter["schema"] = true;
  filter["version"] = true;
  filter["prerelease"] = true;
  filter["release_url"] = true;
  filter["boards"][board] = true;
  JsonDocument doc;
  if (deserializeJson(doc, col.buf.get(), col.n, DeserializationOption::Filter(filter))) {
    snprintf(msg, mcap, "update.json ist kein gültiges JSON.");
    return false;
  }
  const char* ver = doc["version"] | "";
  if ((doc["schema"] | 0) != 1 || !ver[0] || strlen(ver) >= sizeof(g_latest)) {
    snprintf(msg, mcap, "update.json hat ein unbekanntes Format (neuere Firmware über USB oder Datei installieren).");
    return false;
  }
  JsonObjectConst b = doc["boards"][board];
  const char* file = b["file"] | "";
  const char* sha = b["sha256"] | "";
  const uint32_t size = b["size"] | 0u;
  bool build = !b.isNull();
  uint8_t digest[32] = {};
  if (build) {
    bool ok = file[0] && strlen(file) < sizeof(g_file) && !strchr(file, '/') && !strstr(file, "..") && size > 0 &&
              strlen(sha) == 64;
    for (int i = 0; ok && i < 32; ++i) {
      const int hi = hexVal(sha[2 * i]), lo = hexVal(sha[2 * i + 1]);
      if (hi < 0 || lo < 0) ok = false;
      else digest[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    if (!ok) {
      snprintf(msg, mcap, "update.json: Eintrag für dieses Board ist fehlerhaft.");
      return false;
    }
  }
  Lock l;
  g_have_info = true;
  g_have_build = build;
  strlcpy(g_latest, ver, sizeof(g_latest));
  g_latest_pre = doc["prerelease"] | (strchr(ver, '-') != nullptr);
  strlcpy(g_release_url, doc["release_url"] | "", sizeof(g_release_url));
  strlcpy(g_file, build ? file : "", sizeof(g_file));
  g_size = build ? size : 0;
  memcpy(g_sha, digest, sizeof(g_sha));
  bumpLocked();
  return true;
}

// ---- download into the ota module ------------------------------------------------

struct Download {
  mbedtls_sha256_context sha;
};

bool otaSink(void* ctx, const uint8_t* d, size_t n, char* msg, size_t mcap) {
  Download& dl = *static_cast<Download*>(ctx);
  mbedtls_sha256_update_ret(&dl.sha, d, n);
  const ota::Result r = ota::write(&g_owner_tag, d, n);
  if (r.code) {
    snprintf(msg, mcap, "%s", r.message ? r.message : r.code);
    return false;
  }
  return true;
}

bool install(char* msg, size_t mcap) {
  if (!fetchInfo(msg, mcap)) return false;
  char ver[32], file[96];
  uint32_t size;
  uint8_t want[32];
  {
    Lock l;
    switch (evaluateLocked()) {
      case Res::Available: break;
      case Res::UpToDate: snprintf(msg, mcap, "Es gibt keine neuere Version (neueste: %s).", g_latest); return false;
      case Res::BetaOnly:
        snprintf(msg, mcap, "Die neueste Version %s ist eine Beta-Version, Beta-Versionen sind ausgeschaltet.", g_latest);
        return false;
      case Res::NoBuild: snprintf(msg, mcap, "Version %s enthält keine Firmware für dieses Board.", g_latest); return false;
      default: snprintf(msg, mcap, "Keine Versionsangaben."); return false;
    }
    strlcpy(ver, g_latest, sizeof(ver));
    strlcpy(file, g_file, sizeof(file));
    size = g_size;
    memcpy(want, g_sha, sizeof(want));
  }
  const ota::Result st = ota::start(&g_owner_tag, size);
  if (st.code) {
    snprintf(msg, mcap, "%s", st.message ? st.message : st.code);
    return false;
  }
  api::serialLog("warn", "online update: downloading %s (%u bytes)", ver, static_cast<unsigned>(size));
  g_downloading = true;
  {
    Lock l;
    bumpLocked();
  }
  char url[200];
  snprintf(url, sizeof(url), "%s%s", MS_UPDATE_URL, file);
  Download dl;
  mbedtls_sha256_init(&dl.sha);
  mbedtls_sha256_starts_ret(&dl.sha, 0);
  size_t got = 0;
  bool ok = httpGet(url, otaSink, &dl, got, msg, mcap);
  uint8_t digest[32];
  mbedtls_sha256_finish_ret(&dl.sha, digest);
  mbedtls_sha256_free(&dl.sha);
  if (ok && got != size) {
    snprintf(msg, mcap, "Download hat die falsche Größe (%u statt %u Bytes).", static_cast<unsigned>(got),
             static_cast<unsigned>(size));
    ok = false;
  }
  if (ok && memcmp(digest, want, sizeof(digest)) != 0) {
    snprintf(msg, mcap, "Prüfsumme (SHA-256) der heruntergeladenen Datei stimmt nicht mit update.json überein.");
    ok = false;
  }
  // Otherwise the device would see the same "newer" version after every restart
  // (automatic install: once per restart within the hour).
  if (ok && strcmp(ota::newVersion(), ver) != 0) {
    snprintf(msg, mcap, "Die Datei enthält Version %.31s, update.json nennt %.31s.", ota::newVersion(), ver);
    ok = false;
  }
  if (!ok) {
    ota::abort(&g_owner_tag, msg);  // no-op if the ota module failed it already
    g_downloading = false;
    return false;
  }
  const ota::Result fin = ota::finish(&g_owner_tag);  // checks the image, switches the boot slot, restarts
  g_downloading = false;
  if (fin.code) {
    snprintf(msg, mcap, "%s", fin.message ? fin.message : fin.code);
    return false;
  }
  return true;
}

// Runs in the Arduino loop task (core 1, 8 KB stack, like the mail client): no
// extra stack on the heap, which a TLS session needs (~45 KB internal RAM).
void runJob(Job job) {
  char msg[160] = "";
  bool ok;
  if (job == Job::Install) {
    ok = install(msg, sizeof(msg));
  } else {
    ok = fetchInfo(msg, sizeof(msg));
  }
  {
    Lock l;
    g_checked = g_checked || ok;
    if (ok) g_checked_ms = millis();
    if (!ok && job == Job::Check) g_next_check_ms = millis() + kRetryAfterErrorMs;
    setErrorLocked(job == Job::Install ? "install" : "check", ok ? "" : msg);
    if (ok && job == Job::Check) {
      const Res r = evaluateLocked();
      api::serialLog("info", "online update: newest %s, %s", g_latest, toString(r) ? toString(r) : "-");
    }
  }
  if (!ok) api::serialLog("warn", "online update (%s): %s", job == Job::Install ? "install" : "check", msg);
  g_running = Job::None;
  g_busy = false;
}

bool enoughRam() {
#if !MS_FEATURE_TLS
  return false;  // no TLS in this firmware (fw_features.h): the browser fetches
#else
  return core::internalFree() >= kTlsMinFree && core::internalLargestBlock() >= kTlsMinBlock;
#endif
}

bool g_low_ram = false;  // the last attempt was skipped for lack of RAM

Result refuse() {
  if (!g_mtx) return {"unavailable", "online update not initialised"};
#if !MS_FEATURE_TLS
  return {"not_supported", "Diese Firmware lädt nicht selbst über HTTPS (kein TLS, zu wenig Flash). "
                           "Die Weboberfläche lädt das Update über den Browser."};
#endif
  if (!enoughRam())
    return {"low_memory", "Zu wenig freier Arbeitsspeicher, um selbst über HTTPS zu laden (nötig etwa 64 KB). "
                          "Die Weboberfläche lädt das Update dann über den Browser."};
  if (app::ctx().safe_mode) return {"unavailable", "Im abgesicherten Modus nicht verfügbar."};
  if (!net::staConnected()) return {"unavailable", "Keine WLAN-Verbindung (nur über ein WLAN mit Internetzugang möglich)."};
  if (g_busy || g_request != Job::None) return {"busy", "Es läuft bereits eine Prüfung oder ein Download."};
  if (ota::busy() || ota::restarting()) return {"busy", "Es läuft bereits ein Update."};
  return {};
}

}  // namespace

// ---- public -------------------------------------------------------------------------

int compareVersions(const char* a, const char* b) {
  // core x.y.z
  for (int i = 0; i < 3; ++i) {
    char* ea;
    char* eb;
    const unsigned long na = strtoul(a, &ea, 10), nb = strtoul(b, &eb, 10);
    if (na != nb) return na < nb ? -1 : 1;
    a = ea;
    b = eb;
    if (i < 2) {
      if (*a == '.') ++a;
      if (*b == '.') ++b;
    }
  }
  const bool pa = *a == '-', pb = *b == '-';
  if (!pa || !pb) return pa == pb ? 0 : (pa ? -1 : 1);  // a release is newer than its pre-releases
  ++a;
  ++b;
  for (;;) {
    const bool enda = !*a || *a == '+', endb = !*b || *b == '+';
    if (enda || endb) return enda == endb ? 0 : (enda ? -1 : 1);  // fewer identifiers = older
    const size_t la = strcspn(a, ".+"), lb = strcspn(b, ".+");
    const bool numa = la && strspn(a, "0123456789") >= la, numb = lb && strspn(b, "0123456789") >= lb;
    if (numa && numb) {
      const unsigned long na = strtoul(a, nullptr, 10), nb = strtoul(b, nullptr, 10);
      if (na != nb) return na < nb ? -1 : 1;
    } else if (numa != numb) {
      return numa ? -1 : 1;  // numeric identifiers sort before alphanumeric ones
    } else {
      const int c = strncmp(a, b, la < lb ? la : lb);
      if (c) return c < 0 ? -1 : 1;
      if (la != lb) return la < lb ? -1 : 1;
    }
    a += la;
    b += lb;
    if (*a == '.') ++a;
    if (*b == '.') ++b;
  }
}

void begin() {
  if (g_mtx) return;
  g_mtx = xSemaphoreCreateMutex();
  loadSettings();
}

bool busy() { return g_busy; }

void loopOnce(uint32_t now) {
  if (!g_mtx || app::ctx().safe_mode) return;
  const bool up = net::staConnected();
  if (!up) {
    g_net_was_up = false;
  } else if (!g_net_was_up) {
    g_net_was_up = true;
    if (!g_next_set) {
      g_next_check_ms = now + kFirstCheckMinMs + esp_random() % kFirstCheckSpanMs;
      g_next_set = true;
    }
  }
  if (g_busy) return;
  Job want = g_request;
  Settings s;
  {
    Lock l;
    s = g_set;
  }
  if (want == Job::None && up && s.check && g_next_set && static_cast<int32_t>(now - g_next_check_ms) >= 0)
    want = Job::Check;
  if (want == Job::None && up && s.auto_install && !ota::busy() && !ota::restarting()) {
    struct tm t;
    char latest[32];
    bool avail;
    {
      Lock l;
      avail = evaluateLocked() == Res::Available;
      strlcpy(latest, g_latest, sizeof(latest));
    }
    if (avail && !ota::rolledBack(latest) && net::timeSynced() && net::localTime(t) && t.tm_hour == s.hour &&
        (strcmp(g_auto_ver, latest) != 0 || g_auto_yday != t.tm_yday)) {
      strlcpy(g_auto_ver, latest, sizeof(g_auto_ver));
      g_auto_yday = t.tm_yday;
      api::serialLog("warn", "online update: automatic install of %s", latest);
      want = Job::Install;
    }
  }
  if (want == Job::None) return;
  if (!up) {
    g_request = Job::None;
    return;
  }
  // One TLS session at a time (heap); never during an upload.
  if (mail::busy() || ota::busy() || ota::restarting()) return;
  g_request = Job::None;
  g_next_check_ms = now + kCheckEveryMs + esp_random() % kCheckJitterMs;
  g_next_set = true;
  g_low_ram = !enoughRam();
  if (g_low_ram) {  // automatic check: skipped quietly, shown as "device_fetch": false
    if (want == Job::Install) api::serialLog("warn", "online update: not enough RAM for HTTPS, install skipped");
    Lock l;
    bumpLocked();
    return;
  }
  g_running = want;
  g_busy = true;
  runJob(want);  // blocks the loop task for the check (seconds) or the download (up to a minute)
}

Result requestCheck() {
  const Result r = refuse();
  if (r.code) return r;
  g_request = Job::Check;
  return {};
}

Result requestInstall() {
  const Result r = refuse();
  if (r.code) return r;
  g_request = Job::Install;
  return {};
}

Result applySettings(JsonObjectConst in) {
  if (!g_mtx) return {"unavailable", "online update not initialised"};
  Settings s;
  {
    Lock l;
    s = g_set;
  }
  for (JsonPairConst kv : in) {
    const char* k = kv.key().c_str();
    JsonVariantConst v = kv.value();
    if (!strcmp(k, "check") || !strcmp(k, "beta") || !strcmp(k, "auto_install")) {
      if (!v.is<bool>()) return {"invalid_argument", "check, beta and auto_install must be true or false"};
      (!strcmp(k, "check") ? s.check : !strcmp(k, "beta") ? s.beta : s.auto_install) = v.as<bool>();
    } else if (!strcmp(k, "auto_hour")) {
      if (!v.is<int>() || v.as<int>() < 0 || v.as<int>() > 23) return {"invalid_argument", "auto_hour must be 0..23"};
      s.hour = static_cast<uint8_t>(v.as<int>());
    } else {
      return {"invalid_argument", "unknown field (check, beta, auto_install, auto_hour)"};
    }
  }
  Lock l;
  if (s.check == g_set.check && s.beta == g_set.beta && s.auto_install == g_set.auto_install && s.hour == g_set.hour)
    return {};
  if (!saveSettings(s)) return {"storage_error", "NVS write failed"};
  g_set = s;
  bumpLocked();
  return {};
}

void fill(JsonObject o) {
  if (!g_mtx) return;
  Lock l;
  const uint32_t now = millis();
  o["url"] = MS_UPDATE_URL;
  JsonObject s = o["settings"].to<JsonObject>();
  s["check"] = g_set.check;
  s["beta"] = g_set.beta;
  s["auto_install"] = g_set.auto_install;
  s["auto_hour"] = g_set.hour;
  o["available_here"] = !app::ctx().safe_mode;
  o["state"] = !g_busy ? "idle" : g_running == Job::Install ? (g_downloading ? "downloading" : "checking") : "checking";
  const Res r = evaluateLocked();
  o["result"] = toString(r);
  o["update_available"] = r == Res::Available;
  if (g_have_info) {
    JsonObject lt = o["latest"].to<JsonObject>();
    lt["version"] = g_latest;
    lt["prerelease"] = g_latest_pre;
    if (g_release_url[0]) lt["release_url"] = g_release_url;
    if (g_have_build) lt["size"] = g_size;
    lt["rolled_back_here"] = ota::rolledBack(g_latest);
  } else {
    o["latest"] = nullptr;
  }
  if (g_checked) o["checked_ago_s"] = (now - g_checked_ms) / 1000;
  else o["checked_ago_s"] = nullptr;
  if (g_error[0]) {
    JsonObject e = o["error"].to<JsonObject>();
    e["during"] = g_error_job;
    e["message"] = g_error;
  } else {
    o["error"] = nullptr;
  }
  if (g_set.check && g_next_set && !g_busy) {
    const int32_t d = static_cast<int32_t>(g_next_check_ms - now);
    o["next_check_in_s"] = d > 0 ? d / 1000 : 0;
  } else {
    o["next_check_in_s"] = nullptr;
  }
  o["time_synced"] = net::timeSynced();
  // Can the device load over HTTPS itself (RAM)? If not, the web interface
  // offers the same update through the browser.
  const bool ram = enoughRam() && !g_low_ram;
  o["device_fetch"] = ram;
  o["ram_free"] = core::internalFree();
  o["ram_needed"] = kTlsMinFree;
  o["tls_built"] = MS_FEATURE_TLS != 0;
}

Summary summary() {
  Summary s;
  if (!g_mtx) return s;
  Lock l;
  s.available = evaluateLocked() == Res::Available;
  strlcpy(s.latest, g_latest, sizeof(s.latest));
  strlcpy(s.release_url, g_release_url, sizeof(s.release_url));
  s.in_progress = ota::busy() || ota::restarting() || g_downloading;
  s.percent = s.in_progress ? ota::percent() : -1;
  s.gen = g_gen;
  return s;
}

}  // namespace ota_online
