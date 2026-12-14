#include "modbus_server.h"

#include <Arduino.h>
#include <Preferences.h>
#include <ctype.h>
#include <errno.h>
#include <lwip/sockets.h>
#include <math.h>
#include <memory>
#include <new>
#include <string.h>
#include <sys/time.h>

#include "board_profile.h"
#include "core/lazy_mutex.h"
#include "fw_version.h"
#include "modbus_map.h"
#include "netutil.h"
#include "network/net_manager.h"
#include "scanner/meters.h"
#include "scanner/radio_task.h"
#include "scanner/rx_types.h"
#include "storage/sd_log.h"
#include "wmbus_crypto.h"
#include "wmbus_records.h"

namespace modbus {
namespace {

constexpr const char* kNs = "ms_mb";
constexpr uint8_t kMaxClientsBound = 4;
constexpr uint8_t kMaxAllow = 4;
constexpr uint32_t kIdleCloseMs = 120000;   // connection without request
constexpr uint32_t kRefreshMs = 1000;       // values from the meter snapshot
constexpr uint32_t kDayRefreshMs = 60000;   // daily consumption from the log medium
constexpr uint32_t kRetryListenMs = 5000;

struct Config {
  bool enabled = false;
  uint16_t port = 502;
  bool low_first = false;
  uint8_t max_clients = 2;
  uint16_t stale_min = 60;
  char allow[72] = {0};  // "192.168.1.20, 192.168.1.0/24"
};

bool sameConfig(const Config& a, const Config& b) {
  return a.enabled == b.enabled && a.port == b.port && a.low_first == b.low_first && a.max_clients == b.max_clients &&
         a.stale_min == b.stale_min && !strcmp(a.allow, b.allow);
}

struct AllowEntry {
  uint32_t net = 0, mask = 0;  // host byte order
};

struct ClientConn {
  int fd = -1;
  uint32_t last_ms = 0;
  size_t n = 0;
  uint8_t buf[kMaxAdu];
};

struct DayCache {
  char point[9] = {0};
  uint32_t updates = 0;
  uint32_t at_ms = 0;
  bool valid = false;
  float today = NAN, yesterday = NAN;
  bool partial = false;
};

enum class State : uint8_t { Disabled, WaitingNetwork, Listening, Error };

SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  Lock() { xSemaphoreTake(core::lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

// ---- shared state (g_mux) ----------------------------------------------------------
Config g_cfg;
uint32_t g_cfg_gen = 0;
char g_slot[kMaxSlots][9];          // point id per slot, "" = free
PointValues* g_vals = nullptr;      // kMaxSlots, published by the task (allocated when switched on)
SystemValues g_sys;
bool g_vals_valid = false;
State g_state = State::Disabled;
const char* g_last_error = nullptr;
uint32_t g_connections = 0, g_rejected = 0, g_requests = 0, g_exceptions = 0;
uint8_t g_active = 0;
char g_last_client[16] = "";
uint32_t g_last_request_ms = 0;
bool g_task_started = false;

// ---- task-owned ---------------------------------------------------------------------
scanner::MeterEntry* g_snap = nullptr;  // metersCapacity() entries
static_assert(kMaxSlots >= scanner::kMaxMeters, "every measuring point needs a register block");
// Allocated on the first switch-on only (nothing in static RAM while off).
struct Work {
  scanner::ExtrasSnapshot xs;
  PointValues build[kMaxSlots];
  DayCache day[kMaxSlots];
};
Work* g_w = nullptr;
ClientConn* g_clients = nullptr;  // kMaxClientsBound
int g_listen = -1;
uint16_t g_listen_port = 0;
AllowEntry g_allow[kMaxAllow];
uint8_t g_n_allow = 0;
uint32_t g_task_cfg_gen = UINT32_MAX;
uint32_t g_meters_gen = UINT32_MAX;

// ---- settings -------------------------------------------------------------------------
bool parseAllow(const char* s, AllowEntry* out, uint8_t& n) {
  n = 0;
  char tok[24];
  while (*s) {
    while (*s == ' ' || *s == ',' || *s == ';') ++s;
    if (!*s) break;
    size_t k = 0;
    while (*s && *s != ',' && *s != ';' && *s != ' ') {
      if (k + 1 >= sizeof(tok)) return false;
      tok[k++] = *s++;
    }
    tok[k] = 0;
    if (n >= kMaxAllow) return false;
    int prefix = 32;
    if (char* sl = strchr(tok, '/')) {
      *sl = 0;
      char* end = nullptr;
      const long p = strtol(sl + 1, &end, 10);
      if (!sl[1] || *end || p < 8 || p > 32) return false;
      prefix = static_cast<int>(p);
    }
    uint32_t ip;
    if (!netutil::parseIPv4(tok, ip)) return false;
    const uint32_t mask = prefix == 32 ? 0xFFFFFFFFu : ~(0xFFFFFFFFu >> prefix);
    out[n].net = ip & mask;
    out[n].mask = mask;
    ++n;
  }
  return true;
}

void loadConfig(Config& c) {
  Preferences p;
  if (!p.begin(kNs, true)) return;
  c.enabled = p.getBool("en", false);
  c.port = p.getUShort("port", 502);
  c.low_first = p.getBool("lowf", false);
  c.max_clients = p.getUChar("maxc", 2);
  c.stale_min = p.getUShort("stale", 60);
  p.getString("allow", c.allow, sizeof(c.allow));
  char slots[kMaxSlots][9];
  if (p.getBytesLength("slots") == sizeof(slots) && p.getBytes("slots", slots, sizeof(slots)) == sizeof(slots)) {
    for (size_t i = 0; i < kMaxSlots; ++i) {
      slots[i][8] = 0;
      bool ok = true;
      for (size_t k = 0; slots[i][k]; ++k)
        ok = ok && isxdigit(static_cast<unsigned char>(slots[i][k]));
      strlcpy(g_slot[i], ok ? slots[i] : "", 9);
    }
  }
  p.end();
  if (c.port == 0) c.port = 502;
  if (c.max_clients < 1 || c.max_clients > kMaxClientsBound) c.max_clients = 2;
  if (c.stale_min < 1 || c.stale_min > 1440) c.stale_min = 60;
  AllowEntry tmp[kMaxAllow];
  uint8_t n;
  if (!parseAllow(c.allow, tmp, n)) c.allow[0] = 0;
}

bool saveConfig(const Config& c) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  bool ok = p.putBool("en", c.enabled) == 1;
  ok = ok && p.putUShort("port", c.port) == 2;
  ok = ok && p.putBool("lowf", c.low_first) == 1;
  ok = ok && p.putUChar("maxc", c.max_clients) == 1;
  ok = ok && p.putUShort("stale", c.stale_min) == 2;
  ok = ok && p.putString("allow", c.allow) == strlen(c.allow);
  p.end();
  return ok;
}

bool saveSlots(const char (*slots)[9]) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  const bool ok = p.putBytes("slots", slots, kMaxSlots * 9) == kMaxSlots * 9;
  p.end();
  return ok;
}

// Free slots of points that are gone, give new points the lowest free slot.
// Caller holds g_mux. Writes NVS only on a change.
void syncSlotsLocked(const scanner::MeterEntry* snap, size_t n) {
  bool changed = false;
  for (size_t s = 0; s < kMaxSlots; ++s) {
    if (!g_slot[s][0]) continue;
    bool found = false;
    for (size_t i = 0; i < n && !found; ++i) found = !strcmp(snap[i].point.id, g_slot[s]);
    if (!found) {
      g_slot[s][0] = 0;
      changed = true;
    }
  }
  for (size_t i = 0; i < n; ++i) {
    bool has = false;
    for (size_t s = 0; s < kMaxSlots && !has; ++s) has = !strcmp(snap[i].point.id, g_slot[s]);
    if (has) continue;
    for (size_t s = 0; s < kMaxSlots; ++s)
      if (!g_slot[s][0]) {
        strlcpy(g_slot[s], snap[i].point.id, 9);
        changed = true;
        break;
      }
  }
  if (changed) saveSlots(g_slot);
}

// ---- values ---------------------------------------------------------------------------
double extraValue(const scanner::ExtraSnap& v) {
  return static_cast<double>(v.mantissa) * pow(10.0, v.exp10);
}

bool localDate(uint32_t& today, uint32_t& yesterday, uint32_t& before) {
  struct tm t;
  if (!net::localTime(t)) return false;
  auto ymd = [](const struct tm& x) {
    return static_cast<uint32_t>((x.tm_year + 1900) * 10000 + (x.tm_mon + 1) * 100 + x.tm_mday);
  };
  today = ymd(t);
  struct tm a = t;
  a.tm_hour = 12;
  a.tm_min = a.tm_sec = 0;
  a.tm_isdst = -1;
  const time_t noon = net::localMakeTime(a);
  struct tm y, b;
  if (!net::localTimeAt(noon - 86400, y) || !net::localTimeAt(noon - 2 * 86400, b)) return false;
  yesterday = ymd(y);
  before = ymd(b);
  return true;
}

// Consumption today / yesterday of a point from the recorded daily values
// (values of the measuring point, D67), normalised with `factor`.
void refreshDay(const scanner::MeterEntry& e, DayCache& dc, double factor, uint32_t now) {
  const bool same = !strcmp(dc.point, e.point.id);
  if (same && dc.updates == e.stats.updates && now - dc.at_ms < kDayRefreshMs && dc.at_ms) return;
  strlcpy(dc.point, e.point.id, sizeof(dc.point));
  dc.updates = e.stats.updates;
  dc.at_ms = now ? now : 1;
  dc.today = dc.yesterday = NAN;
  dc.partial = false;
  dc.valid = false;
  uint32_t today, yday, before;
  if (!localDate(today, yday, before)) return;
  storage::DayRow rows[4];
  const int n = storage::readDays(e.point.id, rows, 4, 50);
  if (n <= 0) {
    if (n < 0) dc.at_ms = now - kDayRefreshMs + 5000;  // busy: retry in 5 s
    return;
  }
  dc.valid = true;
  auto prevWithValue = [&](int i) {
    for (int p = i - 1; p >= 0; --p)
      if (rows[p].has_value) return p;
    return -1;
  };
  for (int i = 0; i < n; ++i) {
    const storage::DayRow& r = rows[i];
    if (!r.has_value) continue;
    const int p = prevWithValue(i);
    if (r.date == today) {
      if (p >= 0) {
        dc.today = static_cast<float>((r.last - rows[p].last) * factor);
        if (rows[p].date != yday) dc.partial = true;  // includes days without reception
      } else {
        dc.today = static_cast<float>((r.last - r.first) * factor);
        dc.partial = true;  // recording began today
      }
    } else if (r.date == yday && p >= 0) {
      dc.yesterday = static_cast<float>((r.last - rows[p].last) * factor);
      if (rows[p].date != before) dc.partial = true;
    }
  }
}

void buildPoint(const scanner::MeterEntry& e, DayCache& dc, PointValues& p, uint32_t now) {
  const scanner::MeterStats& s = e.stats;
  p = PointValues{};
  p.used = true;
  strlcpy(p.point, e.point.id, sizeof(p.point));
  strlcpy(p.meter_id, e.cfg.id, sizeof(p.meter_id));
  strlcpy(p.name, e.cfg.name, sizeof(p.name));
  p.meter_no = meterNumber(e.cfg.id);
  p.telegrams = s.count;
  p.seen = s.count > 0;
  p.last_ms = s.last_ms;
  if (s.count > 0 || s.seeded) p.rssi = static_cast<int16_t>(lround(s.last_rssi_x2 / 2.0));
  if (s.ident_type || s.count) p.dev_type = s.ident_type;
  p.manufacturer = s.ident_m;
  uint16_t st = kStUsed;
  if (e.point.offset_u || e.point.n_changes) st |= kStChanged;
  const scanner::ValueSnapshot& v = s.value;
  double factor = 1;
  normaliseReading(v.unit, factor, p.unit);
  if (v.has_value) {
    st |= kStValue;
    if (!v.restored) st |= kStFresh;
    p.reading = static_cast<float>(static_cast<double>(v.mantissa) * pow(10.0, v.exp10) * factor);
    p.reading_i_ok = scaledInt(v.mantissa, v.exp10, factor, p.reading_i, p.reading_scale);
    if (v.restored) p.value_utc_ms = v.utc_ms;
  }
  const auto sec = static_cast<wmbus::Security>(s.last_security);
  if (s.count && (sec == wmbus::Security::Encrypted || sec == wmbus::Security::DecryptFailed)) st |= kStKeyMissing;
  const auto dr = static_cast<wmbus::DecodeResult>(v.status);
  if (v.status != 0xFF && !v.has_value &&
      (dr == wmbus::DecodeResult::UnsupportedFormat || dr == wmbus::DecodeResult::Truncated ||
       dr == wmbus::DecodeResult::Scrambled))
    st |= kStDecodeError;
  if (s.count && sec == wmbus::Security::Unsupported) st |= kStDecodeError;
  scanner::ExtrasSnapshot& xs = g_w->xs;
  if (scanner::metersExtras(e.cfg.id, xs)) {
    if (scanner::batteryWarning(xs)) st |= kStBattery;
    if (xs.has_status && ((xs.status & 0x18) || (xs.status & 0x03) >= 2)) st |= kStMeterError;
    auto ex = [&](wmbus::Extra k) -> const scanner::ExtraSnap* {
      const scanner::ExtraSnap& x = xs.v[static_cast<size_t>(k)];
      return x.present && !x.is_date ? &x : nullptr;
    };
    if (auto x = ex(wmbus::Extra::Power)) p.power = static_cast<float>(normalisePower(x->unit, extraValue(*x)));
    if (auto x = ex(wmbus::Extra::Flow)) p.flow = static_cast<float>(normaliseFlow(x->unit, extraValue(*x)));
    if (auto x = ex(wmbus::Extra::FlowTemp)) p.t_flow = static_cast<float>(extraValue(*x));
    if (auto x = ex(wmbus::Extra::ReturnTemp)) p.t_return = static_cast<float>(extraValue(*x));
    if (auto x = ex(wmbus::Extra::TempDiff)) p.t_diff = static_cast<float>(extraValue(*x));
    if (auto x = ex(wmbus::Extra::Volume)) {
      double f;
      uint16_t u;
      if (normaliseReading(x->unit, f, u) && u == kUnitM3) p.volume = static_cast<float>(extraValue(*x) * f);
    }
    // Due date / month values: same quantity as the reading (only if the unit fits).
    auto same = [&](const scanner::ExtraSnap* x, float& out) {
      double f;
      uint16_t u;
      if (x && normaliseReading(x->unit, f, u) && u == p.unit) out = static_cast<float>(extraValue(*x) * f);
    };
    same(ex(wmbus::Extra::DueValue), p.due_value);
    same(ex(wmbus::Extra::MonthValue), p.month_value);
  }
  if (v.has_value) {
    refreshDay(e, dc, factor, now);
    p.today = dc.today;
    p.yesterday = dc.yesterday;
    if (dc.partial) st |= kStDayPartial;
  }
  p.status = st;
}

void buildSystem(SystemValues& sv, uint16_t used) {
  sv = SystemValues{};
  sv.used_slots = used;
  sv.uptime_s = millis() / 1000;
  if (net::timeSynced()) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    sv.unix_time = static_cast<uint32_t>(tv.tv_sec);
  }
  const scanner::RadioStatus rs = scanner::radioStatus();
  sv.radio_state = rs.state == scanner::RadioState::Scanning ? 1 : rs.state == scanner::RadioState::Error ? 2 : 0;
  uint16_t st = 0;
  if (sv.radio_state == 1) st |= kSysRadio;
  if (net::timeSynced()) st |= kSysTime;
  if (storage::mounted() && storage::loggingEnabled()) st |= kSysHistory;
  if (net::staConnected()) st |= kSysWifi;
  sv.status = st;
  sv.own_telegrams = scanner::counters().own_frames.load();
  unsigned a = 0, b = 0, c = 0;
  sscanf(MS_FW_VERSION, "%u.%u.%u", &a, &b, &c);
  sv.fw[0] = static_cast<uint16_t>(a);
  sv.fw[1] = static_cast<uint16_t>(b);
  sv.fw[2] = static_cast<uint16_t>(c);
}

void refreshValues(uint32_t now) {
  const size_t n = scanner::metersSnapshot(g_snap, scanner::metersCapacity());
  char slots[kMaxSlots][9];
  {
    Lock l;
    const uint32_t gen = scanner::metersGeneration();
    if (gen != g_meters_gen) {
      g_meters_gen = gen;
      syncSlotsLocked(g_snap, n);
    }
    memcpy(slots, g_slot, sizeof(slots));
  }
  uint16_t used = 0;
  for (size_t s = 0; s < kMaxSlots; ++s) {
    g_w->build[s] = PointValues{};
    if (!slots[s][0]) continue;
    for (size_t i = 0; i < n; ++i)
      if (!strcmp(g_snap[i].point.id, slots[s])) {
        buildPoint(g_snap[i], g_w->day[s], g_w->build[s], now);
        ++used;
        break;
      }
  }
  SystemValues sv;
  buildSystem(sv, used);
  Lock l;
  memcpy(g_vals, g_w->build, sizeof(PointValues) * kMaxSlots);
  g_sys = sv;
  g_vals_valid = true;
}

// ---- sockets ----------------------------------------------------------------------------
void closeClient(ClientConn& c) {
  if (c.fd >= 0) {
    shutdown(c.fd, SHUT_RDWR);
    close(c.fd);
  }
  c.fd = -1;
  c.n = 0;
}

void closeAll() {
  if (g_clients)
    for (size_t i = 0; i < kMaxClientsBound; ++i) closeClient(g_clients[i]);
  if (g_listen >= 0) close(g_listen);
  g_listen = -1;
  g_listen_port = 0;
  Lock l;
  g_active = 0;
}

bool openListen(uint16_t port) {
  const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd < 0) return false;
  const int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) != 0 || listen(fd, 2) != 0) {
    close(fd);
    return false;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  g_listen = fd;
  g_listen_port = port;
  return true;
}

bool allowed(uint32_t remote_host_order) {
  if (!g_n_allow) return true;
  for (uint8_t i = 0; i < g_n_allow; ++i)
    if ((remote_host_order & g_allow[i].mask) == g_allow[i].net) return true;
  return false;
}

void acceptOne(uint8_t max_clients, uint32_t now) {
  struct sockaddr_in peer = {};
  socklen_t pl = sizeof(peer);
  const int fd = accept(g_listen, reinterpret_cast<struct sockaddr*>(&peer), &pl);
  if (fd < 0) return;
  struct sockaddr_in local = {};
  socklen_t ll = sizeof(local);
  getsockname(fd, reinterpret_cast<struct sockaddr*>(&local), &ll);
  const uint32_t remote_n = peer.sin_addr.s_addr, local_n = local.sin_addr.s_addr;
  char ip[16];
  netutil::formatIPv4(ntohl(remote_n), ip);
  // Open setup WLAN: no meter data to anyone who joined it (like the web UI).
  bool ok = !(net::setupOpenWlan() && net::viaSetupWlan(remote_n, local_n)) && allowed(ntohl(remote_n));
  ClientConn* slot = nullptr;
  uint8_t active = 0;
  for (size_t i = 0; i < kMaxClientsBound; ++i) {
    if (g_clients[i].fd >= 0) ++active;
    else if (!slot) slot = &g_clients[i];
  }
  if (active >= max_clients) ok = false;
  if (!ok || !slot) {
    close(fd);
    Lock l;
    g_rejected++;
    return;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  const int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  slot->fd = fd;
  slot->n = 0;
  slot->last_ms = now;
  Lock l;
  g_connections++;
  g_active = active + 1;
  strlcpy(g_last_client, ip, sizeof(g_last_client));
}

void serveClient(ClientConn& c, const Image& im, const Identity& id, uint32_t now) {
  const int r = recv(c.fd, c.buf + c.n, sizeof(c.buf) - c.n, MSG_DONTWAIT);
  if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
    closeClient(c);
    return;
  }
  if (r < 0) return;
  c.n += static_cast<size_t>(r);
  c.last_ms = now;
  uint8_t out[kMaxAdu];
  Counters cnt;
  for (;;) {
    const int len = aduLength(c.buf, c.n);
    if (len < 0) {  // not Modbus TCP: drop the connection
      closeClient(c);
      break;
    }
    if (len == 0) break;
    const size_t olen = handle(c.buf, static_cast<size_t>(len), im, id, out, &cnt);
    if (send(c.fd, out, olen, MSG_DONTWAIT) != static_cast<int>(olen)) {
      closeClient(c);
      break;
    }
    memmove(c.buf, c.buf + len, c.n - static_cast<size_t>(len));
    c.n -= static_cast<size_t>(len);
  }
  Lock l;
  g_requests += cnt.requests;
  g_exceptions += cnt.exceptions;
  if (cnt.requests) g_last_request_ms = now;
}

void setState(State s, const char* err = nullptr) {
  Lock l;
  g_state = s;
  if (err || s == State::Listening) g_last_error = err;
}

void task(void*) {
  uint32_t last_refresh = 0, last_listen_try = 0;
  for (;;) {
    Config c;
    uint32_t gen;
    {
      Lock l;
      c = g_cfg;
      gen = g_cfg_gen;
    }
    const uint32_t now = millis();
    if (gen != g_task_cfg_gen) {
      g_task_cfg_gen = gen;
      parseAllow(c.allow, g_allow, g_n_allow);
      if (g_listen >= 0 && (!c.enabled || g_listen_port != c.port)) closeAll();
      // fewer connections allowed: close the newest ones
      uint8_t k = 0;
      for (size_t i = 0; i < kMaxClientsBound; ++i)
        if (g_clients[i].fd >= 0 && ++k > c.max_clients) closeClient(g_clients[i]);
    }
    if (!c.enabled) {
      if (g_listen >= 0) closeAll();
      setState(State::Disabled);
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    if (g_listen < 0) {
      if (!net::ready()) {
        setState(State::WaitingNetwork);
        vTaskDelay(pdMS_TO_TICKS(1000));
        continue;
      }
      if (now - last_listen_try >= kRetryListenMs || !last_listen_try) {
        last_listen_try = now ? now : 1;
        if (openListen(c.port)) setState(State::Listening);
        else setState(State::Error, "port_unavailable");
      }
      if (g_listen < 0) {
        vTaskDelay(pdMS_TO_TICKS(500));
        continue;
      }
    }
    if (now - last_refresh >= kRefreshMs || !g_vals_valid) {
      last_refresh = now;
      refreshValues(now);
    }
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(g_listen, &rfds);
    int maxfd = g_listen;
    for (size_t i = 0; i < kMaxClientsBound; ++i)
      if (g_clients[i].fd >= 0) {
        FD_SET(g_clients[i].fd, &rfds);
        if (g_clients[i].fd > maxfd) maxfd = g_clients[i].fd;
      }
    struct timeval tv = {0, 250000};
    const int sel = select(maxfd + 1, &rfds, nullptr, nullptr, &tv);
    if (sel < 0) {
      closeAll();  // e.g. network interface gone: listen again
      setState(State::Error, "socket_error");
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    const uint32_t t = millis();
    if (sel > 0 && FD_ISSET(g_listen, &rfds)) acceptOne(c.max_clients, t);
    Image im;
    Identity id;
    id.product = board::profile().id;
    id.revision = MS_FW_VERSION;
    {
      Lock l;  // values only change in this task; the lock covers the copy of g_sys
      im.sys = g_sys;
    }
    im.slots = g_vals;
    im.low_first = c.low_first;
    im.now_ms = t;
    im.now_utc_ms = net::timeSynced() ? net::utcMsForUptime(t) : 0;
    im.stale_s = static_cast<uint32_t>(c.stale_min) * 60u;
    uint8_t active = 0;
    for (size_t i = 0; i < kMaxClientsBound; ++i) {
      ClientConn& cl = g_clients[i];
      if (cl.fd < 0) continue;
      if (sel > 0 && FD_ISSET(cl.fd, &rfds)) serveClient(cl, im, id, t);
      if (cl.fd >= 0 && t - cl.last_ms > kIdleCloseMs) closeClient(cl);
      if (cl.fd >= 0) ++active;
    }
    Lock l;
    g_active = active;
  }
}

bool startTask() {
  if (g_task_started) return true;
  if (!g_snap) g_snap = scanner::metersSnapshotBuffer();
  if (!g_clients) g_clients = new (std::nothrow) ClientConn[kMaxClientsBound];
  if (!g_w) g_w = new (std::nothrow) Work;
  if (!g_vals) {
    PointValues* v = new (std::nothrow) PointValues[kMaxSlots];
    Lock l;
    g_vals = v;
  }
  if (!g_snap || !g_clients || !g_w || !g_vals) return false;
  // Core 0 next to WiFi/lwIP, priority 1 (below MQTT and the network task):
  // never competes with the radio (core 1, prio 20) or the processor (prio 10).
  if (xTaskCreatePinnedToCore(task, "modbus", 6144, nullptr, 1, nullptr, 0) != pdPASS) return false;
  g_task_started = true;
  return true;
}

const char* toString(State s) {
  switch (s) {
    case State::Disabled: return "disabled";
    case State::WaitingNetwork: return "waiting_network";
    case State::Listening: return "listening";
    default: return "error";
  }
}

void putFloat(JsonObject o, const char* k, float v) {
  if (isnan(v)) o[k] = nullptr;
  else o[k] = v;
}

}  // namespace

void begin() {
  core::lazyMutex(g_mux);
  Config c;
  {
    Lock l;
    memset(g_slot, 0, sizeof(g_slot));
    loadConfig(c);
    g_cfg = c;
    g_cfg_gen++;
  }
  if (c.enabled && !startTask()) {
    Lock l;
    g_state = State::Error;
    g_last_error = "low_memory";
  }
}

bool enabled() {
  Lock l;
  return g_cfg.enabled;
}

const char* stateString() {
  Lock l;
  return toString(g_state);
}

void fillStatus(JsonObject o) {
  Config c;
  {
    Lock l;
    c = g_cfg;
  }
  o["enabled"] = c.enabled;
  o["port"] = c.port;
  o["word_order"] = c.low_first ? "low_first" : "high_first";
  o["max_clients"] = c.max_clients;
  o["stale_minutes"] = c.stale_min;
  o["allow"] = c.allow;
  // Slot assignment for every point, also while the server is off.
  std::unique_ptr<scanner::MeterEntry[]> snap(new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()]);
  size_t n = snap ? scanner::metersSnapshot(snap.get(), scanner::metersCapacity()) : 0;
  Lock l;
  if (snap) syncSlotsLocked(snap.get(), n);
  JsonObject st = o["state"].to<JsonObject>();
  st["status"] = toString(g_state);
  if (g_last_error) st["last_error"] = g_last_error;
  st["clients"] = g_active;
  st["connections"] = g_connections;
  st["rejected"] = g_rejected;
  st["requests"] = g_requests;
  st["exceptions"] = g_exceptions;
  if (g_last_client[0]) st["last_client"] = g_last_client;
  if (g_last_request_ms) st["last_request_ago_ms"] = millis() - g_last_request_ms;
  JsonObject lay = o["layout"].to<JsonObject>();
  lay["version"] = kLayoutVersion;
  lay["slot_stride"] = kSlotStride;
  lay["max_slots"] = kMaxSlots;
  lay["system_base"] = kSystemBase;
  auto fields = [](JsonArray a, const Field* f, size_t nf) {
    static const char* const kKind[] = {"float32", "int32", "uint32", "int16", "uint16"};
    for (size_t i = 0; i < nf; ++i) {
      JsonObject x = a.add<JsonObject>();
      x["offset"] = f[i].offset;
      x["type"] = kKind[static_cast<int>(f[i].kind)];
      x["key"] = f[i].key;
      x["name"] = f[i].name;
      x["unit"] = f[i].unit;
    }
  };
  fields(lay["point"].to<JsonArray>(), kPointFields, kPointFieldCount);
  fields(lay["system"].to<JsonArray>(), kSystemFields, kSystemFieldCount);
  const bool live = g_vals && g_vals_valid && g_state == State::Listening;
  const uint32_t now = millis();
  const int64_t now_utc = net::timeSynced() ? net::utcMsForUptime(now) : 0;
  JsonArray pts = o["points"].to<JsonArray>();
  for (size_t s = 0; s < kMaxSlots; ++s) {
    if (!g_slot[s][0]) continue;
    JsonObject x = pts.add<JsonObject>();
    x["slot"] = s + 1;
    x["point"] = g_slot[s];
    x["register"] = 30001 + s * kSlotStride;
    for (size_t i = 0; i < n; ++i)
      if (!strcmp(snap[i].point.id, g_slot[s])) {
        x["meter_id"] = snap[i].cfg.id;
        x["name"] = snap[i].cfg.name;
      }
    if (!live || !g_vals[s].used || strcmp(g_vals[s].point, g_slot[s])) continue;
    const PointValues& p = g_vals[s];
    JsonObject v = x["values"].to<JsonObject>();
    putFloat(v, "reading", p.reading);
    putFloat(v, "today", p.today);
    putFloat(v, "yesterday", p.yesterday);
    putFloat(v, "power", p.power);
    putFloat(v, "flow", p.flow);
    putFloat(v, "t_flow", p.t_flow);
    putFloat(v, "t_return", p.t_return);
    putFloat(v, "t_diff", p.t_diff);
    putFloat(v, "volume", p.volume);
    putFloat(v, "due_value", p.due_value);
    putFloat(v, "month_value", p.month_value);
    if (p.rssi != kNoInt16) v["rssi"] = p.rssi;
    else v["rssi"] = nullptr;
    const uint32_t age = ageSeconds(p, now, now_utc);
    if (age != kNoUInt32) v["age"] = age;
    else v["age"] = nullptr;
    v["status"] = statusAt(p, age, static_cast<uint32_t>(c.stale_min) * 60u);
    v["unit"] = p.unit;
    if (p.reading_i_ok) {
      v["reading_i"] = p.reading_i;
      v["reading_scale"] = p.reading_scale;
    }
    v["telegrams"] = p.telegrams;
  }
}

Result applyConfig(JsonObjectConst in) {
  Config base;
  {
    Lock l;
    base = g_cfg;
  }
  Config c = base;
  auto flag = [&](const char* k, bool& dst) -> bool {
    JsonVariantConst v = in[k];
    if (v.isNull()) return true;
    if (!v.is<bool>()) return false;
    dst = v.as<bool>();
    return true;
  };
  if (!flag("enabled", c.enabled)) return {"invalid_argument", "enabled: boolean expected"};
  if (!in["port"].isNull()) {
    if (!in["port"].is<int>() || in["port"].as<int>() < 1 || in["port"].as<int>() > 65535)
      return {"invalid_argument", "port: 1..65535"};
    const int p = in["port"].as<int>();
    if (p == 80 || p == 53) return {"invalid_argument", "port: 80 and 53 are used by the device"};
    c.port = static_cast<uint16_t>(p);
  }
  if (!in["word_order"].isNull()) {
    const char* w = in["word_order"] | "";
    if (!strcmp(w, "high_first")) c.low_first = false;
    else if (!strcmp(w, "low_first")) c.low_first = true;
    else return {"invalid_argument", "word_order: high_first | low_first"};
  }
  if (!in["max_clients"].isNull()) {
    if (!in["max_clients"].is<int>() || in["max_clients"].as<int>() < 1 || in["max_clients"].as<int>() > kMaxClientsBound)
      return {"invalid_argument", "max_clients: 1..4"};
    c.max_clients = static_cast<uint8_t>(in["max_clients"].as<int>());
  }
  if (!in["stale_minutes"].isNull()) {
    if (!in["stale_minutes"].is<int>() || in["stale_minutes"].as<int>() < 1 || in["stale_minutes"].as<int>() > 1440)
      return {"invalid_argument", "stale_minutes: 1..1440"};
    c.stale_min = static_cast<uint16_t>(in["stale_minutes"].as<int>());
  }
  if (!in["allow"].isNull()) {
    if (!in["allow"].is<const char*>()) return {"invalid_argument", "allow: string expected"};
    const char* s = in["allow"].as<const char*>();
    AllowEntry tmp[kMaxAllow];
    uint8_t n;
    if (strlen(s) >= sizeof(c.allow) || !parseAllow(s, tmp, n))
      return {"invalid_argument", "allow: up to 4 IPv4 addresses or networks (a.b.c.d/n, n 8..32), separated by commas"};
    strlcpy(c.allow, s, sizeof(c.allow));
  }
  // Slots: {"<point id>": n}. Applied onto the current assignment; points
  // not named keep their slot unless it is taken by a named one (then they
  // move to the lowest free slot).
  char slots[kMaxSlots][9];
  bool slots_changed = false;
  JsonObjectConst sl = in["slots"];
  if (!in["slots"].isNull() && sl.isNull()) return {"invalid_argument", "slots: object {point id: 1..16}"};
  std::unique_ptr<scanner::MeterEntry[]> snap;
  size_t n = 0;
  if (!sl.isNull()) {
    snap.reset(new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()]);
    if (!snap) return {"low_memory", "not enough memory, retry"};
    n = scanner::metersSnapshot(snap.get(), scanner::metersCapacity());
    {
      Lock l;
      syncSlotsLocked(snap.get(), n);
      memcpy(slots, g_slot, sizeof(slots));
    }
    char want[kMaxSlots][9] = {};
    for (JsonPairConst kv : sl) {
      const char* key = kv.key().c_str();
      char pt[9];
      if (!scanner::metersPointKey(key, pt)) return {"not_found", "slots: unknown measuring point"};
      if (!kv.value().is<int>() || kv.value().as<int>() < 1 || kv.value().as<int>() > kMaxSlots)
        return {"invalid_argument", "slots: number 1..16 expected"};
      const int s = kv.value().as<int>() - 1;
      if (want[s][0] && strcmp(want[s], pt)) return {"invalid_argument", "slots: two measuring points in one slot"};
      strlcpy(want[s], pt, 9);
    }
    for (size_t s = 0; s < kMaxSlots; ++s) {  // named points leave their old slots
      if (!slots[s][0]) continue;
      for (size_t w = 0; w < kMaxSlots; ++w)
        if (want[w][0] && !strcmp(want[w], slots[s])) slots[s][0] = 0;
    }
    char displaced[kMaxSlots][9];
    size_t nd = 0;
    for (size_t s = 0; s < kMaxSlots; ++s)
      if (want[s][0]) {
        if (slots[s][0]) strlcpy(displaced[nd++], slots[s], 9);
        strlcpy(slots[s], want[s], 9);
      }
    for (size_t d = 0; d < nd; ++d)
      for (size_t s = 0; s < kMaxSlots; ++s)
        if (!slots[s][0]) {
          strlcpy(slots[s], displaced[d], 9);
          break;
        }
    slots_changed = true;
  }
  const bool cfg_changed = !sameConfig(c, base);
  if (cfg_changed && !saveConfig(c)) return {"storage_error", "NVS write failed"};
  {
    Lock l;
    if (slots_changed && memcmp(slots, g_slot, sizeof(slots))) {
      if (!saveSlots(slots)) return {"storage_error", "NVS write failed"};
      memcpy(g_slot, slots, sizeof(slots));  // the task picks it up with its next refresh
    }
    g_cfg = c;
    g_cfg_gen++;
  }
  if (c.enabled && !startTask()) return {"low_memory", "not enough memory for the Modbus server"};
  return {};
}

void fillBackup(JsonObject o) {
  Lock l;
  o["enabled"] = g_cfg.enabled;
  o["port"] = g_cfg.port;
  o["word_order"] = g_cfg.low_first ? "low_first" : "high_first";
  o["max_clients"] = g_cfg.max_clients;
  o["stale_minutes"] = g_cfg.stale_min;
  o["allow"] = g_cfg.allow;
  JsonObject s = o["slots"].to<JsonObject>();
  for (size_t i = 0; i < kMaxSlots; ++i)
    if (g_slot[i][0]) s[g_slot[i]] = i + 1;
}

}  // namespace modbus
