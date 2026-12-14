#include "sd_log.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SPI.h>
#include <algorithm>
#include <ctype.h>
#include <errno.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_timer.h>
#include <esp_vfs_fat.h>
#include <math.h>
#include <memory>
#include <new>
#include <sd_defines.h>
#include <sd_diskio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <vfs_api.h>

#include "ff.h"
#include "diskio.h"

#include "api/serial_api.h"
#include "board_profile.h"
#include "core/system_info.h"
#include "core/lazy_mutex.h"
#include "network/net_manager.h"
#include "scanner/meters.h"
#include "scanner/processor.h"
#include "scanner/telegram_store.h"
#include "wmbus_frame.h"
#include "wmbus_header.h"
#include "wmbus_records.h"

namespace storage {

namespace {

// Medium: SD card (boards with a slot) or a dedicated LittleFS partition
// "mslog" in the internal flash (boards without a slot whose partition table
// has it). Paths below the mount point are the same on both.
enum class Medium : uint8_t { None, Sd, Flash };
Medium g_medium = Medium::None;
const char* g_mount = "/sd";
constexpr const char* kFlashLabel = "mslog";
constexpr const char* kFlashMount = "/mslog";
constexpr uint8_t kFlashMaxFiles = 3;
constexpr uint64_t kFlashMinFree = 256ULL * 1024ULL;  // at least, else 10 % of the partition
inline bool isFlash() { return g_medium == Medium::Flash; }
constexpr const char* kNs = "ms_sd";
constexpr uint32_t kSpiHz = 10000000;
constexpr uint32_t kMountRetryMs = 30000;
constexpr uint32_t kFreeCheckMs = 5UL * 60UL * 1000UL;
constexpr uint64_t kMinFreeBytes = 32ULL * 1024ULL * 1024ULL;
constexpr uint32_t kJobBase = 3000000;  // distinct from other job id ranges
// Without NTP time a telegram waits in the RAM ring for the clock, at most
// this long or until the ring is nearly full; then it goes to unsynced.csv.
constexpr uint32_t kTimeWaitMs = 10UL * 60UL * 1000UL;
constexpr uint32_t kRingReserve = 8;
constexpr size_t kMaxHistoryRows = 101;

inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// ---- settings ---------------------------------------------------------------
struct Settings {
  bool logging = true;            // default off on the flash medium (loadSettings)
  bool raw = true;
  uint8_t retention_months = 24;  // 0 = keep everything
  uint8_t flush_minutes = 15;     // flash only: telegrams wait in the RAM ring, written in blocks
};

enum class State : uint8_t { NotInProfile, NoCard, NoFilesystem, Mounted, Full, Error, Ejected, Formatting };
const char* toString(State s) {
  switch (s) {
    case State::NotInProfile: return "not_in_profile";
    case State::NoCard: return "no_card";
    case State::NoFilesystem: return "no_filesystem";
    case State::Mounted: return "mounted";
    case State::Full: return "full";
    case State::Error: return "error";
    case State::Ejected: return "ejected";
    case State::Formatting: return "formatting";
  }
  return "unknown";
}

class SdFs : public fs::FS {
 public:
  SdFs() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}
  void mountAt(const char* m) { _impl->mountpoint(m); }
};
SdFs g_fs;
fs::LittleFSFS g_lfs;
SPIClass g_spi(HSPI);
uint8_t g_pdrv = 0xFF;
bool g_spi_started = false;

// File system access: logger task and API readers (short, with timeout).
SemaphoreHandle_t g_mux = nullptr;
struct Lock {
  bool ok;
  explicit Lock(uint32_t wait_ms = portMAX_DELAY)
      : ok(xSemaphoreTake(core::lazyMutex(g_mux), wait_ms == portMAX_DELAY ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms)) == pdTRUE) {}
  ~Lock() {
    if (ok) xSemaphoreGive(g_mux);
  }
};
portMUX_TYPE g_spin = portMUX_INITIALIZER_UNLOCKED;  // settings, requests, job

Settings g_set;

struct Status {
  volatile State state = State::NoCard;
  const char* last_error = nullptr;  // static strings only
  uint8_t card_type = CARD_NONE;
  uint64_t card_bytes = 0;
  uint64_t total_bytes = 0, free_bytes = 0;
  uint8_t fs_type = 0;  // FS_FAT12/16/32
  uint32_t mounts = 0, mount_failures = 0;
  uint32_t lines_written = 0, days_written = 0;
  uint64_t bytes_written = 0;
  uint32_t write_errors = 0;
  uint32_t write_max_ms = 0;
  uint32_t records_missed = 0;    // left the RAM ring before they were written
  uint32_t unsynced_lines = 0;
  uint32_t files_deleted = 0;     // retention / free space
  uint32_t last_write_ms = 0;
  uint32_t pending = 0;
  uint32_t flushes = 0;           // flash: completed block writes
  uint32_t flush_max_ms = 0;      // flash: longest drain pass (file system time, loop task)
  bool waiting_for_time = false;
  bool rebuild_pending = false;
};
Status g_st;

// Free space kept on the medium; below it the oldest telegram files go.
uint64_t minFreeBytes() {
  if (!isFlash()) return kMinFreeBytes;
  const uint64_t r = g_st.total_bytes / 10;
  return r > kFlashMinFree ? r : kFlashMinFree;
}

// Flash: block writes. Telegrams stay in the RAM ring until the oldest has
// waited flush_minutes (or the ring fills up / a restart is coming), then the
// whole backlog is written in one pass with one open file at a time.
uint32_t g_pending_since = 0;
bool g_flushing = false;
volatile bool g_req_flush = false;

struct Job {
  uint32_t id = 0;
  uint8_t phase = 0;  // 0 none, 1 queued, 2 running, 3 done
  bool ok = false;
  const char* message = nullptr;
  uint32_t duration_ms = 0;
};
Job g_job;
uint32_t g_job_seq = 0;
volatile bool g_req_mount = false, g_req_eject = false;

// ---- per-meter state (task only, or under g_mux) ------------------------------
struct Agg {  // running aggregate of one local day
  char id[9] = {0};
  uint32_t date = 0;
  double first = 0, last = 0;
  uint8_t decimals = 0;
  bool has_value = false;
  uint32_t n = 0;
  float rmin = 0, rmax = 0;
  char unit[8] = {0};
  // Course of the day (0.9.15): last value of each local hour as offset to
  // `first` (float is enough for a day's consumption) and telegrams per hour.
  float hdelta[24] = {0};
  uint8_t hvals[24] = {0};  // telegrams with a value in that hour (saturating)
};
std::unique_ptr<Agg[]> g_aggs;  // metersCapacity() entries, allocated in begin()
size_t g_agg_n = 0;
struct AggRange {  // for (auto& a : g_agg)
  Agg* begin() const { return g_aggs.get(); }
  Agg* end() const { return g_aggs.get() + g_agg_n; }
} g_agg;
char g_dir_ok[scanner::kMaxMeters][9];  // meter dirs created since mount
uint32_t g_last_seq = 0;

// Work buffers of the logger task, allocated at start (heap, not static DRAM).
struct Work {
  scanner::TelegramRecord rec;
  uint8_t data[wmbus::kMaxData];
  wmbus::Reading rd;
  char line[820];
  char path[64];
};
Work* g_w = nullptr;

// ---- helpers ----------------------------------------------------------------------
Settings settings() {
  portENTER_CRITICAL(&g_spin);
  Settings s = g_set;
  portEXIT_CRITICAL(&g_spin);
  return s;
}

void loadSettings() {
  Settings s;
  Preferences p;
  s.logging = !isFlash();  // flash: off until the user switches it on (wear, write pauses)
  if (p.begin(kNs, true)) {
    s.logging = p.getBool("log", s.logging);
    s.raw = p.getBool("raw", true);
    s.retention_months = p.getUChar("ret", 24);
    s.flush_minutes = p.getUChar("fl", 15);
    p.end();
  }
  if (s.retention_months > 120) s.retention_months = 24;
  if (s.flush_minutes < 1 || s.flush_minutes > 60) s.flush_minutes = 15;
  portENTER_CRITICAL(&g_spin);
  g_set = s;
  portEXIT_CRITICAL(&g_spin);
}

bool saveSettings(const Settings& s) {
  Preferences p;
  if (!p.begin(kNs, false)) return false;
  bool ok = p.putBool("log", s.logging) == 1;
  ok = ok && p.putBool("raw", s.raw) == 1;
  ok = ok && p.putUChar("ret", s.retention_months) == 1;
  ok = ok && p.putUChar("fl", s.flush_minutes) == 1;
  p.end();
  return ok;
}

uint32_t dateOf(const struct tm& t) {
  return static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
}

bool todayLocal(uint32_t& date) {
  struct tm t;
  if (!net::localTime(t)) return false;
  date = dateOf(t);
  return true;
}

// "YYYY-MM-DD..." at the start of s -> YYYYMMDD (0 if not a date)
uint32_t parseDate(const char* s) {
  if (strlen(s) < 10 || s[4] != '-' || s[7] != '-') return 0;
  for (int i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (s[i] < '0' || s[i] > '9') return 0;
  return static_cast<uint32_t>(atoi(s) * 10000 + atoi(s + 5) * 100 + atoi(s + 8));
}

void fmtDate(uint32_t d, char* out, size_t cap) {
  snprintf(out, cap, "%04lu-%02lu-%02lu", static_cast<unsigned long>(d / 10000),
           static_cast<unsigned long>(d / 100 % 100), static_cast<unsigned long>(d % 100));
}

uint8_t decimalsOf(const char* s) {
  const char* dot = strchr(s, '.');
  if (!dot) return 0;
  size_t n = 0;
  for (const char* p = dot + 1; *p >= '0' && *p <= '9'; ++p) ++n;
  return static_cast<uint8_t>(n > 9 ? 9 : n);
}

// Split a CSV line on ';' in place. Returns number of fields.
size_t splitFields(char* line, char** f, size_t cap) {
  size_t n = 0;
  char* p = line;
  while (n < cap) {
    f[n++] = p;
    char* q = strchr(p, ';');
    if (!q) break;
    *q = 0;
    p = q + 1;
  }
  // strip line end of the last field
  char* e = f[n - 1] + strcspn(f[n - 1], "\r\n");
  *e = 0;
  return n;
}

bool ensureDir(const char* path) {
  struct stat st;
  if (stat(path, &st) == 0) return S_ISDIR(st.st_mode);
  return mkdir(path, 0775) == 0;
}

bool ensureMeterDir(const char* id) {
  for (auto& d : g_dir_ok)
    if (!strcmp(d, id)) return true;
  char p[48];
  snprintf(p, sizeof(p), "%s/meterscope/tel/%s", g_mount, id);
  if (!ensureDir(p)) return false;
  for (auto& d : g_dir_ok)
    if (!d[0]) {
      strlcpy(d, id, sizeof(d));
      break;
    }
  return true;
}

bool appendDay(const struct Agg& a);

Agg* aggFor(const char* id, bool create) {
  for (auto& a : g_agg)
    if (a.id[0] && !strcmp(a.id, id)) return &a;
  if (!create) return nullptr;
  Agg* slot = nullptr;
  for (auto& a : g_agg)
    if (!a.id[0]) {
      slot = &a;
      break;
    }
  if (!slot) {  // all used (meters were replaced): take the oldest day
    if (!g_agg_n) return nullptr;
    slot = g_agg.begin();
    for (auto& a : g_agg)
      if (a.date < slot->date) slot = &a;
    appendDay(*slot);
  }
  *slot = Agg{};
  strlcpy(slot->id, id, sizeof(slot->id));
  return slot;
}

void writeError(const char* why) {
  g_st.write_errors++;
  g_st.last_error = why;
}

// Append text to a file, writing `header` first if the file is new.
bool g_file_busy = false;  // last open failed because the only file slot is in use

// SD: one FatFs file slot (shared with downloads), so every line is opened,
// appended and closed.
//
// Flash: the lines of one drain pass are staged in RAM and written per file
// at closeOpen(), each file opened, appended and closed once. Reason: after a
// reopen LittleFS copies the last (partial) block of a file before appending,
// so the interleaved telegrams of several meters cost about one 4 KB erase per
// line (measured 2026-12-04: 17-22 erases and 1.0-1.3 s per 15-minute block
// with two meters). Without the staging buffer (no memory) the last file is
// kept open instead.
FILE* g_open = nullptr;
char g_open_path[64] = "";

constexpr size_t kStageBytes = 32 * 1024;
constexpr uint8_t kStagePaths = scanner::kMaxMeters;  // one telegram file per meter and flush
struct StagePath {
  char path[64];
  const char* header;
};
StagePath* g_sp = nullptr;  // g_sp_cap entries, allocated with the staging buffer
uint8_t g_sp_cap = 0, g_sp_n = 0;
uint8_t* g_stage = nullptr;  // entries: [path index][len lo][len hi][bytes]
size_t g_stage_len = 0;

bool commitStage() {
  if (!g_sp_n) return true;
  bool ok = true;
  for (uint8_t i = 0; i < g_sp_n; ++i) {
    const uint32_t t0 = nowMs();
    struct stat st;
    const bool need_header = g_sp[i].header && !(stat(g_sp[i].path, &st) == 0 && st.st_size > 0);
    FILE* f = fopen(g_sp[i].path, "a");
    if (!f) {
      ok = false;
      continue;
    }
    bool w = !need_header || fputs(g_sp[i].header, f) >= 0;
    for (size_t p = 0; p + 3 <= g_stage_len;) {
      const size_t n = g_stage[p + 1] | (static_cast<size_t>(g_stage[p + 2]) << 8);
      if (g_stage[p] == i && w) w = fwrite(g_stage + p + 3, 1, n, f) == n;
      p += 3 + n;
    }
    w = fclose(f) == 0 && w;
    ok = ok && w;
    const uint32_t dt = nowMs() - t0;
    if (dt > g_st.write_max_ms) g_st.write_max_ms = dt;
  }
  g_sp_n = 0;
  g_stage_len = 0;
  if (ok) g_st.last_write_ms = nowMs();
  return ok;
}

// Writes staged lines and closes the open file. False on a write error.
bool closeOpen() {
  bool ok = commitStage();
  if (!g_open) return ok;
  ok = fclose(g_open) == 0 && ok;
  g_open = nullptr;
  g_open_path[0] = 0;
  return ok;
}

int stageIndex(const char* path) {
  for (uint8_t i = 0; i < g_sp_n; ++i)
    if (!strcmp(g_sp[i].path, path)) return i;
  return -1;
}

bool stageLine(const char* path, const char* header, const char* line) {
  const size_t n = strlen(line);
  if (n > 0xFFFF || 3 + n > kStageBytes) return false;
  int idx = stageIndex(path);
  if ((idx < 0 && g_sp_n == g_sp_cap) || g_stage_len + 3 + n > kStageBytes) {
    if (!commitStage()) writeError("flash log write failed");
    idx = -1;
  }
  if (idx < 0) {
    idx = g_sp_n++;
    strlcpy(g_sp[idx].path, path, sizeof(g_sp[idx].path));
    g_sp[idx].header = header;
  }
  g_stage[g_stage_len] = static_cast<uint8_t>(idx);
  g_stage[g_stage_len + 1] = static_cast<uint8_t>(n & 0xFF);
  g_stage[g_stage_len + 2] = static_cast<uint8_t>(n >> 8);
  memcpy(g_stage + g_stage_len + 3, line, n);
  g_stage_len += 3 + n;
  g_st.bytes_written += n;
  return true;
}

bool appendLine(const char* path, const char* header, const char* line) {
  if (isFlash() && g_stage) return stageLine(path, header, line);
  const uint32_t t0 = nowMs();
  bool need_header = false;
  if (!g_open || strcmp(g_open_path, path) != 0) {
    if (!closeOpen()) writeError("file close failed");
    struct stat st;
    need_header = header && !(stat(path, &st) == 0 && st.st_size > 0);
    g_open = fopen(path, "a");
    g_file_busy = !g_open && (errno == ENFILE || errno == EMFILE);
    if (!g_open) return false;
    strlcpy(g_open_path, path, sizeof(g_open_path));
  }
  bool ok = true;
  if (need_header) ok = fputs(header, g_open) >= 0;
  ok = ok && fputs(line, g_open) >= 0;
  if (!isFlash() || !ok) ok = closeOpen() && ok;
  const uint32_t dt = nowMs() - t0;
  if (dt > g_st.write_max_ms) g_st.write_max_ms = dt;
  if (ok) {
    g_st.bytes_written += strlen(line);
    g_st.last_write_ms = nowMs();
  }
  return ok;
}

const char* kTelHeader =
    "time_local;time_utc;value;unit;value_source;meter_status;rssi_dbm;mode;crc;decode;seq;boot_id;raw_hex\n";
const char* kDayHeader = "date;first_value;last_value;unit;telegrams;rssi_min_dbm;rssi_max_dbm\n";

bool appendDay(const Agg& a) {
  if (!a.date || !a.id[0]) return true;
  char path[48], d[16], fv[24] = "", lv[24] = "";
  snprintf(path, sizeof(path), "%s/meterscope/daily", g_mount);
  if (!ensureDir(path)) return false;
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, a.id);
  fmtDate(a.date, d, sizeof(d));
  if (a.has_value) {
    snprintf(fv, sizeof(fv), "%.*f", a.decimals, a.first);
    snprintf(lv, sizeof(lv), "%.*f", a.decimals, a.last);
  }
  char line[128];
  snprintf(line, sizeof(line), "%s;%s;%s;%s;%lu;%.1f;%.1f\n", d, fv, lv, a.unit, static_cast<unsigned long>(a.n),
           a.rmin, a.rmax);
  const bool ok = appendLine(path, kDayHeader, line);
  if (ok) g_st.days_written++;
  else writeError("daily file write failed");
  return ok;
}

void aggAdd(Agg& a, uint32_t date, int hour, bool has_value, double v, uint8_t dec, const char* unit, float rssi) {
  if (a.date && date != a.date) {
    if (date < a.date) return;  // clock went back: keep the newer day
    appendDay(a);
    const Agg keep = a;
    a = Agg{};
    strlcpy(a.id, keep.id, sizeof(a.id));
  }
  if (!a.date) {
    a.date = date;
    a.rmin = a.rmax = rssi;
  }
  a.n++;
  if (rssi < a.rmin) a.rmin = rssi;
  if (rssi > a.rmax) a.rmax = rssi;
  if (has_value) {
    if (!a.has_value) a.first = v;
    a.has_value = true;
    a.last = v;
    if (hour >= 0 && hour < 24) {
      a.hdelta[hour] = static_cast<float>(v - a.first);
      if (a.hvals[hour] < 255) a.hvals[hour]++;
    }
    if (dec > a.decimals) a.decimals = dec;
    strlcpy(a.unit, unit, sizeof(a.unit));
  }
}

// ---- mount ----------------------------------------------------------------------------
// Replaces sdcard_mount() of Arduino-ESP32 2.0.17. When f_mount() fails there
// (no card, no file system), esp_vfs_fat_unregister_path() frees the FATFS
// object while FatFs' volume table still points to it; the next f_mount()
// deletes a "mutex" from freed memory -> CORRUPT HEAP abort every few mount
// retries without a card (found 2026-12-06, TTGO LoRa32 V2.0). Same steps
// here, but the volume is taken out of FatFs while the object is still valid.
bool mountCard(uint8_t pdrv, const char* path, uint8_t max_files) {
  const char drv[3] = {static_cast<char>('0' + pdrv), ':', 0};
  FATFS* fs = nullptr;
  if (esp_vfs_fat_register(path, drv, max_files, &fs) != ESP_OK) return false;
  if (f_mount(fs, drv, 1) != FR_OK) {
    f_mount(nullptr, drv, 0);  // deletes the sync object, clears the volume slot
    esp_vfs_fat_unregister_path(path);
    return false;
  }
  return true;
}

void unmountFs() {
  closeOpen();
  if (isFlash()) {
    g_lfs.end();
    return;
  }
  if (g_pdrv == 0xFF) return;
  sdcard_unmount(g_pdrv);  // f_mount(NULL), marks the card uninitialised
  esp_vfs_fat_unregister_path(g_mount);
}

void refreshFree() {
  if (isFlash()) {
    const size_t total = g_lfs.totalBytes(), used = g_lfs.usedBytes();
    g_st.total_bytes = total;
    g_st.free_bytes = total > used ? total - used : 0;
    return;
  }
  char drv[3] = {static_cast<char>('0' + g_pdrv), ':', 0};
  DWORD free_clst = 0;
  FATFS* fs = nullptr;
  if (f_getfree(drv, &free_clst, &fs) == FR_OK && fs) {
    const uint64_t csize = static_cast<uint64_t>(fs->csize) * 512ULL;
    g_st.total_bytes = static_cast<uint64_t>(fs->n_fatent - 2) * csize;
    g_st.free_bytes = static_cast<uint64_t>(free_clst) * csize;
    g_st.fs_type = fs->fs_type;
  }
}

uint32_t lastDailyDate(const char* id);
void rebuildDays();

bool afterMount();

// True if block 0 or 1 of the partition holds a LittleFS superblock. Only a
// partition that never held one is formatted without asking (nothing to lose).
bool hasLfsSuperblock() {
  const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, kFlashLabel);
  if (!part) return false;
  for (uint32_t block = 0; block < 2; ++block) {
    char buf[64];
    if (esp_partition_read(part, block * 4096, buf, sizeof(buf)) != ESP_OK) continue;
    for (size_t i = 0; i + 8 <= sizeof(buf); ++i)
      if (!memcmp(buf + i, "littlefs", 8)) return true;
  }
  return false;
}

#ifdef MS_FLASH_LOG_FILLTEST
// Test build only: fills the log partition with synthetic day files of the
// dummy meter 99999999 (marked as synthetic) until less than half the
// reserve is free, so housekeeping has to delete the oldest ones.
void fillTest() {
  char p[64];
  snprintf(p, sizeof(p), "%s/meterscope/tel/99999999", g_mount);
  ensureDir(p);
  static char blk[1024];
  for (size_t i = 0; i < sizeof(blk); ++i) blk[i] = (i % 64 == 63) ? '\n' : 'S';
  memcpy(blk, "synthetic test data, not a telegram ", 36);
  refreshFree();
  const uint32_t t0 = nowMs();
  int n = 0;
  for (int day = 1; day <= 60 && g_st.free_bytes > minFreeBytes() / 2; ++day, ++n) {
    snprintf(p, sizeof(p), "%s/meterscope/tel/99999999/2026-%02d-%02d.csv", g_mount, 1 + (day - 1) / 28,
             1 + (day - 1) % 28);
    FILE* f = fopen(p, "w");
    if (!f) break;
    for (int k = 0; k < 256; ++k) fwrite(blk, 1, sizeof(blk), f);  // 256 KB
    fclose(f);
    refreshFree();
  }
  api::serialLog("warn", "flash log FILLTEST: %d synthetic files, %lu KB free (reserve %lu KB), %lu ms", n,
                 static_cast<unsigned long>(g_st.free_bytes >> 10), static_cast<unsigned long>(minFreeBytes() >> 10),
                 static_cast<unsigned long>(nowMs() - t0));
}
#endif

bool tryMountFlash() {
  unmountFs();
  if (!g_lfs.begin(false, kFlashMount, kFlashMaxFiles, kFlashLabel)) {
    g_st.mount_failures++;
    if (hasLfsSuperblock()) {  // damaged: keep it, the user decides (format action)
      g_st.state = State::NoFilesystem;
      g_st.last_error = "file system in the log partition damaged (format to reuse)";
      return false;
    }
    // Erasing the whole partition pauses flash/PSRAM access for a while: one
    // time only, after the partition table was installed.
    api::serialLog("info", "flash log: empty partition, creating the file system");
    const uint32_t t0 = nowMs();
    if (!g_lfs.format() || !g_lfs.begin(false, kFlashMount, kFlashMaxFiles, kFlashLabel)) {
      g_st.state = State::Error;
      g_st.last_error = "log partition could not be formatted";
      return false;
    }
    api::serialLog("info", "flash log: file system created in %lu ms", static_cast<unsigned long>(nowMs() - t0));
  }
  const bool ok = afterMount();
#ifdef MS_FLASH_LOG_FILLTEST
  if (ok) fillTest();
#endif
  return ok;
}

bool tryMount() {
  if (isFlash()) return tryMountFlash();
  const board::Profile& p = board::profile();
  if (!g_spi_started) {
    g_spi.begin(p.sd_sck, p.sd_miso, p.sd_mosi, -1);
    g_spi_started = true;
  }
  if (g_pdrv == 0xFF) {
    g_pdrv = sdcard_init(p.sd_cs, &g_spi, kSpiHz);
    if (g_pdrv == 0xFF) {
      g_st.state = State::Error;
      g_st.last_error = "no free FAT drive";
      return false;
    }
  }
  unmountFs();
  // One open file at a time: every FatFs file object has its own 4 KB sector
  // buffer (FF_MAX_SS = 4096 in this SDK). A busy slot (download running) is
  // reported as ENFILE and retried, not treated as a card error.
  if (!mountCard(g_pdrv, g_mount, 1)) {
    g_st.mount_failures++;
    const uint8_t t = sdcard_type(g_pdrv);
    g_st.card_type = t;
    if (t != CARD_NONE && t != CARD_UNKNOWN) {
      DWORD n = 0;
      if (disk_ioctl(g_pdrv, GET_SECTOR_COUNT, &n) == RES_OK) g_st.card_bytes = static_cast<uint64_t>(n) * 512ULL;
      g_st.state = State::NoFilesystem;
    } else {
      g_st.card_bytes = 0;
      g_st.state = State::NoCard;
    }
    return false;
  }
  g_fs.mountAt(g_mount);
  g_st.card_type = sdcard_type(g_pdrv);
  g_st.card_bytes = static_cast<uint64_t>(sdcard_num_sectors(g_pdrv)) * 512ULL;
  return afterMount();
}

bool afterMount() {
  g_st.mounts++;
  if (isFlash() && !g_stage) {  // PSRAM; internal RAM only if plenty is free
    g_stage = static_cast<uint8_t*>(heap_caps_malloc(kStageBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!g_stage && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > 3 * kStageBytes)
      g_stage = static_cast<uint8_t*>(heap_caps_malloc(kStageBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (g_stage && !g_sp) {
      const uint8_t cap = static_cast<uint8_t>(std::min<size_t>(kStagePaths, scanner::metersCapacity()));
      g_sp = new (std::nothrow) StagePath[cap];
      if (g_sp) {
        g_sp_cap = cap;
      } else {
        free(g_stage);
        g_stage = nullptr;
      }
    }
    if (!g_stage) api::serialLog("warn", "flash log: no staging buffer, lines are appended directly");
  }
  g_st.last_error = nullptr;
  memset(g_dir_ok, 0, sizeof(g_dir_ok));
  char path[40];
  snprintf(path, sizeof(path), "%s/meterscope", g_mount);
  bool ok = ensureDir(path);
  snprintf(path, sizeof(path), "%s/meterscope/tel", g_mount);
  ok = ok && ensureDir(path);
  snprintf(path, sizeof(path), "%s/meterscope/daily", g_mount);
  ok = ok && ensureDir(path);
  refreshFree();
  g_st.state = ok ? State::Mounted : State::Error;
  if (!ok) g_st.last_error = "directory could not be created (write protected?)";
  for (auto& a : g_agg) a = Agg{};
  g_st.rebuild_pending = true;
  api::serialLog("info", "%s: mounted, %lu KB total, %lu KB free", isFlash() ? "flash log" : "sd",
                 static_cast<unsigned long>(g_st.total_bytes >> 10), static_cast<unsigned long>(g_st.free_bytes >> 10));
  return ok;
}

// ---- rebuild the day aggregates from the telegram files after a mount ---------------
// Lines are in time order within a month file. Returns the offset of the
// first line whose date is > `after` (scanning backwards in 2 KB steps).
long offsetAfter(FILE* f, uint32_t after) {
  if (fseek(f, 0, SEEK_END) != 0) return 0;
  long pos = ftell(f);
  char* buf = g_w->line;  // 512-byte steps; the caller reuses the buffer afterwards
  while (pos > 0) {
    pos = pos > 512 ? pos - 512 : 0;
    fseek(f, pos, SEEK_SET);
    const size_t n = fread(buf, 1, 512, f);
    buf[n] = 0;
    const char* line = buf;
    if (pos > 0) {
      const char* nl = strchr(buf, '\n');
      if (!nl) continue;
      line = nl + 1;
    }
    const uint32_t d = parseDate(line);
    if (pos == 0 || (d && d <= after)) return pos + (line - buf);
  }
  return 0;
}

// Telegram file name -> date key: "YYYY-MM.csv" (SD, month file) -> YYYYMM31,
// "YYYY-MM-DD.csv" (flash, day file) -> YYYYMMDD, anything else -> 0.
uint32_t fileKey(const char* n) {
  const size_t len = strlen(n);
  if (len == 11 && !strcmp(n + 7, ".csv")) {
    char t[16];
    snprintf(t, sizeof(t), "%.7s-31", n);
    return parseDate(t);
  }
  if (len == 14 && !strcmp(n + 10, ".csv")) return parseDate(n);
  return 0;
}

// `id`: meter whose telegram files are read; day values go to `point` with
// the offset of that meter (D67).
void rebuildMeter(const char* id, const char* point, int64_t off, uint32_t today) {
  const uint32_t last_day = lastDailyDate(point);
  Agg* a = aggFor(point, true);
  if (!a) return;
  // Files that can hold days after last_day up to today, oldest first:
  // SD the current month and the previous one if the daily file ends before
  // it; flash the day files in that range (directory order is not sorted).
  uint32_t keys[40];
  size_t nm = 0;
  if (isFlash()) {
    snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s", g_mount, id);
    if (DIR* d = opendir(g_w->path)) {
      while (struct dirent* e = readdir(d)) {
        const uint32_t k = fileKey(e->d_name);
        if (k > last_day && k <= today && nm < 40) keys[nm++] = k;
      }
      closedir(d);
    }
    std::sort(keys, keys + nm);
  } else {
    const uint32_t y = today / 10000, m = today / 100 % 100;
    const uint32_t py = m == 1 ? y - 1 : y, pm = m == 1 ? 12 : m - 1;
    if (last_day < y * 10000 + m * 100) keys[nm++] = (py * 100 + pm) * 100;
    keys[nm++] = (y * 100 + m) * 100;
  }
  for (size_t i = 0; i < nm; ++i) {
    const unsigned long ky = keys[i] / 10000, km = keys[i] / 100 % 100, kd = keys[i] % 100;
    if (isFlash())
      snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s/%04lu-%02lu-%02lu.csv", g_mount, id, ky, km, kd);
    else
      snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s/%04lu-%02lu.csv", g_mount, id, ky, km);
    FILE* f = fopen(g_w->path, "r");
    if (!f) continue;
    fseek(f, offsetAfter(f, last_day), SEEK_SET);
    while (fgets(g_w->line, sizeof(g_w->line), f)) {
      const uint32_t d = parseDate(g_w->line);
      if (!d || d <= last_day || d > today) continue;
      char* fld[8];
      if (splitFields(g_w->line, fld, 8) < 7) continue;
      const bool hv = fld[2][0] != 0;
      // fld[0]: local time "YYYY-MM-DD HH:MM:SS"
      const int hour = strlen(fld[0]) >= 13 ? atoi(fld[0] + 11) : -1;
      uint8_t dec = decimalsOf(fld[2]);
      double v = hv ? strtod(fld[2], nullptr) : 0;
      if (hv && off) {
        v += static_cast<double>(off) / scanner::kMicro;
        const uint8_t od = static_cast<uint8_t>(scanner::microDecimals(off));
        if (od > dec) dec = od;
      }
      aggAdd(*a, d, hour, hv, v, dec, fld[3], static_cast<float>(strtod(fld[6], nullptr)));
    }
    fclose(f);
  }
  if (a->date && a->date < today) {  // device was off at midnight: close that day
    appendDay(*a);
    const Agg keep = *a;
    *a = Agg{};
    strlcpy(a->id, keep.id, sizeof(a->id));
  }
}

void rebuildDays() {
  uint32_t today;
  if (!todayLocal(today)) return;  // retried once NTP time is there
  scanner::MeterEntry* snap = new (std::nothrow) scanner::MeterEntry[scanner::metersCapacity()];
  if (!snap) return;  // retried next second
  const size_t n = scanner::metersSnapshot(snap, scanner::metersCapacity());
  char ids[scanner::kMaxMeters][9], pts[scanner::kMaxMeters][9];
  int64_t offs[scanner::kMaxMeters];
  for (size_t i = 0; i < n; ++i) {
    strlcpy(ids[i], snap[i].cfg.id, sizeof(ids[i]));
    strlcpy(pts[i], snap[i].point.id, sizeof(pts[i]));
    offs[i] = snap[i].point.offset_u;
  }
  delete[] snap;
  for (size_t i = 0; i < n; ++i) rebuildMeter(ids[i], pts[i], offs[i], today);
  g_st.rebuild_pending = false;
}

// Last line of the daily file -> its date (0 if none).
uint32_t lastDailyDate(const char* id) {
  char path[48];
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, id);
  FILE* f = fopen(path, "r");
  if (!f) return 0;
  uint32_t d = 0;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  const long pos = size > 256 ? size - 256 : 0;
  fseek(f, pos, SEEK_SET);
  char buf[257];
  const size_t n = fread(buf, 1, 256, f);
  buf[n] = 0;
  fclose(f);
  // last complete line
  char* end = buf + n;
  while (end > buf && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
  char* start = strrchr(buf, '\n');
  d = parseDate(start ? start + 1 : buf);
  return d;
}

// ---- writing telegrams ----------------------------------------------------------
// Returns false if the record must be retried later (file slot busy).
bool writeRecord(const scanner::TelegramRecord& r, const Settings& s) {
  wmbus::Header h = r.hdr;
  size_t data_len = 0;
  wmbus::Security sec;
  // Re-strips and, for own meters with a stored key, decrypts (RAM only).
  const bool crc_ok = scanner::restoreTelegram(r, g_w->data, sizeof(g_w->data), data_len, h, sec);
  bool has_value = false;
  char val[24] = "", unit[8] = "", st[6] = "";
  const char* src = "";
  double v = 0;
  uint8_t dec = 0;
  if (crc_ok) {
    g_w->rd = wmbus::decodeReading(g_w->data, data_len, h);
    if (g_w->rd.has_value) {
      has_value = true;
      wmbus::formatDecimal(g_w->rd.value.mantissa, g_w->rd.value.exp10, val, sizeof(val));
      strlcpy(unit, g_w->rd.value.unit, sizeof(unit));
      src = g_w->rd.value_from_walk_by ? "walk_by" : "telegram";
      v = strtod(val, nullptr);
      dec = decimalsOf(val);
    }
    if (g_w->rd.extras.has_status) snprintf(st, sizeof(st), "0x%02X", g_w->rd.extras.status);
  }
  const int64_t utc = net::utcMsForUptime(r.uptime_ms);
  char tl[24] = "", tu[28] = "";
  uint32_t date = 0;
  int hour = -1;
  if (utc > 0) {
    const time_t sec = static_cast<time_t>(utc / 1000);
    struct tm lt, gt;
    net::localTimeAt(sec, lt);
    gmtime_r(&sec, &gt);
    strftime(tl, sizeof(tl), "%Y-%m-%d %H:%M:%S", &lt);
    strftime(tu, sizeof(tu), "%Y-%m-%dT%H:%M:%SZ", &gt);
    date = dateOf(lt);
    hour = lt.tm_hour;
    if (isFlash())  // one file per day: free space can be recovered day by day
      snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s/%04d-%02d-%02d.csv", g_mount, h.id,
               lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    else
      snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s/%04d-%02d.csv", g_mount, h.id, lt.tm_year + 1900,
               lt.tm_mon + 1);
  } else {
    snprintf(g_w->path, sizeof(g_w->path), "%s/meterscope/tel/%s/unsynced.csv", g_mount, h.id);
  }
  if (!ensureMeterDir(h.id)) {
    writeError("meter directory could not be created");
    return true;
  }
  const float rssi = r.rssi_dbm_x2 / 2.0f;
  int k = snprintf(g_w->line, sizeof(g_w->line), "%s;%s;%s;%s;%s;%s;%.1f;%s;%s;%s;%lu;%s;", tl, tu, val, unit, src, st,
                   rssi, scanner::toString(r.mode), wmbus::toString(r.crc), scanner::toString(r.decode),
                   static_cast<unsigned long>(r.seq), core::bootId());
  if (s.raw && k > 0) {
    static const char hx[] = "0123456789ABCDEF";
    for (size_t i = 0; i < r.raw_len && static_cast<size_t>(k) + 3 < sizeof(g_w->line); ++i) {
      g_w->line[k++] = hx[r.raw[i] >> 4];
      g_w->line[k++] = hx[r.raw[i] & 15];
    }
  }
  if (k < 0 || static_cast<size_t>(k) + 2 > sizeof(g_w->line)) k = static_cast<int>(sizeof(g_w->line)) - 2;
  g_w->line[k++] = '\n';
  g_w->line[k] = 0;
  if (!appendLine(g_w->path, kTelHeader, g_w->line)) {
    if (g_file_busy) return false;  // download in progress: retry
    writeError("telegram file write failed");
    return true;
  }
  g_st.lines_written++;
  if (!date) {
    g_st.unsynced_lines++;
    return true;
  }
  // Day values belong to the measuring point (D67): its key, and the reading
  // of the point (device reading + offset). Telegram files stay per meter.
  char point[9];
  int64_t off = 0;
  if (!scanner::metersPointOf(h.id, point, off)) strlcpy(point, h.id, sizeof(point));
  if (has_value && off) {
    v += static_cast<double>(off) / scanner::kMicro;
    const uint8_t od = static_cast<uint8_t>(scanner::microDecimals(off));
    if (od > dec) dec = od;
  }
  if (Agg* a = aggFor(point, true)) aggAdd(*a, date, hour, has_value, v, dec, unit, rssi);
  return true;
}

void drainRing(const Settings& s) {
  uint32_t oldest, newest;
  scanner::storeRange(oldest, newest);
  if (newest == 0 || newest <= g_last_seq) {
    g_st.pending = 0;
    g_st.waiting_for_time = false;
    return;
  }
  if (oldest > g_last_seq + 1) {
    g_st.records_missed += oldest - g_last_seq - 1;
    g_last_seq = oldest - 1;
  }
  g_st.pending = newest - g_last_seq;
  // SD: a few per second. Flash: a block pass writes up to 64 per second
  // until the backlog is gone, with the file kept open between lines.
  const int per_pass = isFlash() ? 64 : 8;
  for (int i = 0; i < per_pass; ++i) {
    if (scanner::storeQuery(g_last_seq, -1, &g_w->rec, 1) != 1) break;
    if (!net::timeSynced()) {
      const bool old = nowMs() - g_w->rec.uptime_ms > kTimeWaitMs;
      const bool ring_full = newest - g_last_seq + kRingReserve >= scanner::storeCapacity();
      g_st.waiting_for_time = !(old || ring_full);
      if (g_st.waiting_for_time) return;
    } else {
      g_st.waiting_for_time = false;
    }
    if (!writeRecord(g_w->rec, s)) return;  // file slot busy: keep pending
    g_last_seq = g_w->rec.seq;
    g_st.pending = newest > g_last_seq ? newest - g_last_seq : 0;
  }
}

// ---- retention / free space -------------------------------------------------------------
// Deletes the oldest telegram file over all meters whose date key (fileKey)
// is below `before`; with `unsynced` the unsynced.csv files instead (no
// date, only as a last resort for free space). Daily value files are never
// deleted. Returns true if a file was deleted.
bool deleteOldestFile(uint32_t before, bool unsynced) {
  char tel[32];
  snprintf(tel, sizeof(tel), "%s/meterscope/tel", g_mount);
  DIR* d = opendir(tel);
  if (!d) return false;
  char best[96] = "";
  uint32_t best_key = 0xFFFFFFFF;
  while (struct dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    char sub[72];
    snprintf(sub, sizeof(sub), "%s/%.32s", tel, e->d_name);
    DIR* m = opendir(sub);
    if (!m) continue;
    while (struct dirent* f = readdir(m)) {
      const char* n = f->d_name;
      const uint32_t key = unsynced ? (strcmp(n, "unsynced.csv") ? 0 : 1) : fileKey(n);
      if (key && key < best_key && (unsynced || key < before)) {
        best_key = key;
        snprintf(best, sizeof(best), "%s/%.16s", sub, n);
      }
    }
    closedir(m);
  }
  closedir(d);
  if (!best[0]) return false;
  if (unlink(best) != 0) return false;
  g_st.files_deleted++;
  api::serialLog("info", "%s: deleted old log file (retention/free space)", isFlash() ? "flash log" : "sd");
  return true;
}

void housekeeping(const Settings& s) {
  closeOpen();
  refreshFree();
  uint32_t today;
  const bool have_date = todayLocal(today);
  if (s.retention_months && have_date) {
    uint32_t y = today / 10000, m = today / 100 % 100;
    // first month that is kept
    int32_t total = static_cast<int32_t>(y * 12 + (m - 1)) - (s.retention_months - 1);
    const uint32_t keep_from = static_cast<uint32_t>(total / 12) * 100 + static_cast<uint32_t>(total % 12 + 1);
    for (int i = 0; i < 64 && deleteOldestFile(keep_from * 100 + 1, false); ++i) {
    }
  }
  // Free space: oldest files first, never the one being written (SD: the
  // current month, flash: today), then unsynced.csv.
  const uint32_t before = !have_date ? 0xFFFFFFFF : (isFlash() ? today : today / 100 * 100 + 1);
  const uint64_t min_free = minFreeBytes();
  for (int i = 0; i < 64 && g_st.free_bytes < min_free; ++i) {
    if (!deleteOldestFile(before, false) && !deleteOldestFile(0, true)) break;
    refreshFree();
  }
  if (g_st.state == State::Mounted && g_st.free_bytes < min_free) {
    g_st.state = State::Full;
    api::serialLog("warn", "%s full, logging paused", isFlash() ? "flash log" : "sd card");
  } else if (g_st.state == State::Full && g_st.free_bytes >= min_free) {
    g_st.state = State::Mounted;
  }
}

void runFormat() {
  const uint32_t t0 = nowMs();
  bool ok = false;
  const char* msg = "formatted";
  {
    Lock l;
    g_st.state = State::Formatting;
    unmountFs();
    if (isFlash()) {
      // label was set by the first begin(); erases the whole log partition
      ok = g_lfs.format();
      if (!ok) msg = "format failed";
    } else if (g_pdrv == 0xFF) {
      msg = "card driver not initialised";
    } else {
      char drv[3] = {static_cast<char>('0' + g_pdrv), ':', 0};
      void* work = malloc(FF_MAX_SS);
      if (!work) {
        msg = "out of memory";
      } else {
        // FM_ANY: FAT16 for small cards, FAT32 otherwise (no exFAT support).
        const FRESULT r = f_mkfs(drv, FM_ANY, 0, work, FF_MAX_SS);
        free(work);
        if (r != FR_OK) msg = r == FR_NOT_READY ? "no card" : "format failed";
        ok = r == FR_OK;
      }
    }
    unmountFs();
    if (!tryMount() && ok) {
      ok = false;
      msg = "formatted, but mounting failed";
    }
  }
  api::serialLog(ok ? "info" : "warn", "%s: format %s", isFlash() ? "flash log" : "sd", ok ? "done" : msg);
  portENTER_CRITICAL(&g_spin);
  g_job.ok = ok;
  g_job.message = msg;
  g_job.duration_ms = nowMs() - t0;
  g_job.phase = 3;
  portEXIT_CRITICAL(&g_spin);
}

uint32_t g_next_mount = 0, g_next_house = 0, g_next_day_check = 0, g_last_tick = 0;
bool g_first_house = true;
bool g_started = false;

void tick() {
  uint32_t& next_mount = g_next_mount;
  uint32_t& next_house = g_next_house;
  uint32_t& next_day_check = g_next_day_check;
  bool& first_house = g_first_house;
  {
    const uint32_t now = nowMs();
    bool do_format = false;
    portENTER_CRITICAL(&g_spin);
    if (g_job.phase == 1) {
      g_job.phase = 2;
      do_format = true;
    }
    portEXIT_CRITICAL(&g_spin);
    if (do_format) runFormat();

    if (g_req_eject) {
      g_req_eject = false;
      Lock l;
      uint32_t today = 0;
      todayLocal(today);
      for (auto& a : g_agg) {  // close finished days; today is rebuilt from the month file
        if ((g_st.state == State::Mounted || g_st.state == State::Full) && a.date && a.date < today) appendDay(a);
        a = Agg{};
      }
      unmountFs();
      g_st.state = State::Ejected;
      api::serialLog("info", "sd: ejected, card can be removed");
    }
    if (g_req_mount) {
      g_req_mount = false;
      Lock l;
      tryMount();
      next_mount = now + kMountRetryMs;
    }

    const State st = g_st.state;
    // Flash: mounted once after start (and on request); no automatic retries
    // of a damaged or failed partition (a retry could erase it again).
    if ((st == State::NoCard || (!isFlash() && (st == State::NoFilesystem || st == State::Error))) &&
        static_cast<int32_t>(now - next_mount) >= 0) {
      Lock l;
      tryMount();
      next_mount = now + kMountRetryMs;
      first_house = true;
    }

    if (g_st.state == State::Mounted || g_st.state == State::Full) {
      const Settings s = settings();
      Lock l;
      if (g_st.rebuild_pending && net::timeSynced()) rebuildDays();
      // While the rebuild still waits for NTP time, drainRing only writes
      // records that cannot wait any longer (unsynced.csv, no day values).
      if (g_st.state == State::Mounted && s.logging && !(g_st.rebuild_pending && net::timeSynced())) {
        bool due = true;
        if (isFlash()) {
          uint32_t o, n;
          scanner::storeRange(o, n);
          const uint32_t pend = n > g_last_seq ? n - g_last_seq : 0;
          if (pend == 0) {
            g_pending_since = 0;
            g_flushing = false;
            g_st.pending = 0;
            due = false;
          } else {
            if (!g_pending_since) g_pending_since = now;
            if (!g_flushing &&
                (g_req_flush || now - g_pending_since >= static_cast<uint32_t>(s.flush_minutes) * 60000UL ||
                 pend * 2 >= scanner::storeCapacity())) {
              g_flushing = true;
              housekeeping(s);  // make room before the block is written
            }
            due = g_flushing && g_st.state == State::Mounted;
            if (!due) g_st.pending = pend;
          }
          g_req_flush = false;
        }
        if (due) {
          const uint32_t errs = g_st.write_errors;
          const uint32_t t0 = nowMs();
          drainRing(s);
          if (isFlash()) {
            if (!closeOpen()) writeError("flash log write failed");
            const uint32_t dt = nowMs() - t0;
            if (dt > g_st.flush_max_ms) g_st.flush_max_ms = dt;
            if (g_st.pending == 0 && !g_st.waiting_for_time) {
              g_flushing = false;
              g_pending_since = 0;
              g_st.flushes++;
            }
          }
          if (g_st.write_errors != errs && !tryMount()) {  // card removed or broken
            api::serialLog("warn", "%s: write failed, medium not available", isFlash() ? "flash log" : "sd");
          }
        }
      } else if (!s.logging) {
        uint32_t o, n;
        scanner::storeRange(o, n);
        g_last_seq = n;  // logging off: nothing is pending
        g_st.pending = 0;
      }
      // Close finished days only when no telegrams of them are still waiting
      // in the RAM ring (flash block writes lag up to flush_minutes).
      if (static_cast<int32_t>(now - next_day_check) >= 0 && (!isFlash() || g_st.pending == 0)) {
        next_day_check = now + 60000;
        uint32_t today;
        if (todayLocal(today))
          for (auto& a : g_agg)
            if (a.date && a.date < today) {
              appendDay(a);
              const Agg keep = a;
              a = Agg{};
              strlcpy(a.id, keep.id, sizeof(a.id));
            }
      }
      if (first_house || static_cast<int32_t>(now - next_house) >= 0) {
        first_house = false;
        next_house = now + kFreeCheckMs;
        housekeeping(s);
      }
      if (!closeOpen()) writeError("file close failed");
    }
  }
}

// ---- history reading (API / mail task, under g_mux) -------------------------------------
bool parseDayLine(char* line, DayRow& r) {
  const uint32_t d = parseDate(line);
  if (!d) return false;
  char* f[8];
  if (splitFields(line, f, 8) < 7) return false;
  r = DayRow{};
  r.date = d;
  r.has_value = f[1][0] && f[2][0];
  if (r.has_value) {
    r.first = strtod(f[1], nullptr);
    r.last = strtod(f[2], nullptr);
    r.decimals = decimalsOf(f[2]);
  }
  strlcpy(r.unit, f[3], sizeof(r.unit));
  r.telegrams = strtoul(f[4], nullptr, 10);
  r.rssi_min = strtof(f[5], nullptr);
  r.rssi_max = strtof(f[6], nullptr);
  return true;
}

void rowFromAgg(const Agg& a, DayRow& r) {
  r = DayRow{};
  r.date = a.date;
  r.first = a.first;
  r.last = a.last;
  r.decimals = a.decimals;
  r.has_value = a.has_value;
  r.today = true;
  r.telegrams = a.n;
  r.rssi_min = a.rmin;
  r.rssi_max = a.rmax;
  strlcpy(r.unit, a.unit, sizeof(r.unit));
}

double roundTo(double v, uint8_t dec) {
  const double f = pow(10.0, dec);
  return round(v * f) / f;
}

}  // namespace

// ---------------------------------------------------------------------------
void begin() {
  core::lazyMutex(g_mux);  // may already exist: a command can arrive first
  if (board::profile().sd_cs >= 0) {
    g_medium = Medium::Sd;
    g_mount = "/sd";
  } else if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, kFlashLabel)) {
    g_medium = Medium::Flash;  // no slot, but the partition table has the log partition
    g_mount = kFlashMount;
  }
  loadSettings();
  if (g_medium == Medium::None) {
    g_st.state = State::NotInProfile;
    return;
  }
  // The board profiles keep SD and radio on separate SPI buses (HSPI/VSPI).
  // Core 0, lowest application priority: never competes with the radio.
  g_w = new (std::nothrow) Work();
  g_aggs.reset(new (std::nothrow) Agg[scanner::metersCapacity()]);
  if (g_aggs) g_agg_n = scanner::metersCapacity();
  if (!g_w || !g_aggs) {
    g_st.state = State::Error;
    g_st.last_error = "out of memory";
    return;
  }
  g_started = true;  // work happens in loopOnce() (Arduino loop task, priority 1)
}

void loopOnce() {
  if (!g_started) return;
  const uint32_t now = nowMs();
  if (now - g_last_tick < 1000) return;
  g_last_tick = now;
  tick();
}

const char* stateString() { return toString(g_st.state); }
bool mounted() { return g_st.state == State::Mounted || g_st.state == State::Full; }
bool loggingEnabled() { return settings().logging; }
uint64_t freeBytes() { return mounted() ? g_st.free_bytes : 0; }
const char* medium() { return isFlash() ? "flash" : (g_medium == Medium::Sd ? "sd" : "none"); }
void requestFlush() { g_req_flush = true; }

bool problem(const char** why) {
  const Settings s = settings();
  if (!s.logging || g_st.state == State::NotInProfile || g_st.state == State::Ejected ||
      g_st.state == State::Formatting)
    return false;
  const char* w = nullptr;
  const bool fl = isFlash();
  switch (g_st.state) {
    case State::NoCard:
      if (g_st.mounts > 0 && !fl) w = "SD-Karte nicht mehr erkannt";  // only if it was there before
      break;
    case State::NoFilesystem:
      w = fl ? "Aufzeichnungsbereich im Flash beschädigt (Formatieren nötig)"
             : "SD-Karte ohne lesbares Dateisystem (Formatieren nötig)";
      break;
    case State::Full: w = fl ? "Aufzeichnungsbereich im Flash voll, Aufzeichnung pausiert" : "SD-Karte voll, Aufzeichnung pausiert"; break;
    case State::Error: w = fl ? "Aufzeichnung im Flash: Schreibfehler" : "SD-Karte: Schreibfehler"; break;
    default: break;
  }
  if (why) *why = w;
  return w != nullptr;
}

fs::FS& fs() {
  if (isFlash()) return g_lfs;
  return g_fs;
}

void fillStatus(JsonObject o) {
  const Settings s = settings();
  o["state"] = toString(g_st.state);
  o["medium"] = medium();
  o["present_in_profile"] = board::profile().sd_cs >= 0;
  static const char* const types[] = {"none", "mmc", "sd", "sdhc", "unknown"};
  o["card_type"] = isFlash() ? "flash" : types[g_st.card_type < 5 ? g_st.card_type : 4];
  o["card_bytes"] = g_st.card_bytes;
  if (mounted()) {
    o["filesystem"] = isFlash() ? "LittleFS"
                                : (g_st.fs_type == FS_FAT32 ? "FAT32" : (g_st.fs_type == FS_FAT16 ? "FAT16" : "FAT12"));
    o["total_bytes"] = g_st.total_bytes;
    o["free_bytes"] = g_st.free_bytes;
  }
  o["last_error"] = g_st.last_error;
  JsonObject c = o["settings"].to<JsonObject>();
  c["logging"] = s.logging;
  c["raw_hex"] = s.raw;
  c["retention_months"] = s.retention_months;
  c["min_free_mb"] = static_cast<uint32_t>(kMinFreeBytes >> 20);  // SD; flash: min_free_bytes
  c["min_free_bytes"] = minFreeBytes();
  if (isFlash()) c["flush_minutes"] = s.flush_minutes;
  JsonObject k = o["counters"].to<JsonObject>();
  k["mounts"] = g_st.mounts;
  k["mount_failures"] = g_st.mount_failures;
  k["lines_written"] = g_st.lines_written;
  k["days_written"] = g_st.days_written;
  k["bytes_written"] = g_st.bytes_written;
  k["write_errors"] = g_st.write_errors;
  k["write_max_ms"] = g_st.write_max_ms;
  k["flushes"] = g_st.flushes;
  k["flush_max_ms"] = g_st.flush_max_ms;
  k["records_missed"] = g_st.records_missed;
  k["unsynced_lines"] = g_st.unsynced_lines;
  k["files_deleted"] = g_st.files_deleted;
  k["pending"] = g_st.pending;
  o["waiting_for_time"] = g_st.waiting_for_time;
  if (g_st.last_write_ms) o["last_write_ago_ms"] = nowMs() - g_st.last_write_ms;
  if (isFlash() && g_pending_since && s.logging) {
    const uint32_t waited = nowMs() - g_pending_since, due = static_cast<uint32_t>(s.flush_minutes) * 60000UL;
    o["next_flush_in_s"] = waited >= due ? 0 : (due - waited) / 1000;
  }
  if (isFlash()) return;  // no pins
  JsonObject pins = o["pins"].to<JsonObject>();
  pins["sck"] = board::profile().sd_sck;
  pins["miso"] = board::profile().sd_miso;
  pins["mosi"] = board::profile().sd_mosi;
  pins["cs"] = board::profile().sd_cs;
  pins["shares_radio_spi"] = board::profile().sd_shares_radio_spi;
}

Result applyConfig(JsonObjectConst in) {
  Settings s = settings();
  if (!in["logging"].isNull()) {
    if (!in["logging"].is<bool>()) return {"invalid_argument", "logging: boolean expected"};
    s.logging = in["logging"].as<bool>();
  }
  if (!in["raw_hex"].isNull()) {
    if (!in["raw_hex"].is<bool>()) return {"invalid_argument", "raw_hex: boolean expected"};
    s.raw = in["raw_hex"].as<bool>();
  }
  if (!in["retention_months"].isNull()) {
    if (!in["retention_months"].is<int>() || in["retention_months"].as<int>() < 0 ||
        in["retention_months"].as<int>() > 120)
      return {"invalid_argument", "retention_months: 0..120 (0 = keep everything)"};
    s.retention_months = static_cast<uint8_t>(in["retention_months"].as<int>());
  }
  if (!in["flush_minutes"].isNull()) {
    if (!in["flush_minutes"].is<int>() || in["flush_minutes"].as<int>() < 1 || in["flush_minutes"].as<int>() > 60)
      return {"invalid_argument", "flush_minutes: 1..60"};
    s.flush_minutes = static_cast<uint8_t>(in["flush_minutes"].as<int>());
  }
  if (!saveSettings(s)) return {"storage_error", "NVS write failed"};
  portENTER_CRITICAL(&g_spin);
  g_set = s;
  portEXIT_CRITICAL(&g_spin);
  return {};
}

Result action(const char* a) {
  if (g_medium == Medium::None) return {"not_supported", "no SD slot and no log partition on this board"};
  if (g_st.state == State::Formatting) return {"busy", "formatting in progress"};
  if (!strcmp(a, "flush")) {  // write the waiting telegrams now (flash block writes)
    if (!mounted()) return {"conflict", "log medium not mounted"};
    g_req_flush = true;
    return {};
  }
  if (!strcmp(a, "eject")) {
    if (isFlash()) return {"not_supported", "internal flash cannot be ejected"};
    if (!mounted()) return {"conflict", "no card mounted"};
    g_req_eject = true;
    return {};
  }
  if (!strcmp(a, "mount")) {
    g_req_mount = true;
    return {};
  }
  return {"invalid_argument", "action must be mount|eject|flush"};
}

uint32_t startFormat(JsonObjectConst in, Result& r) {
  if (g_medium == Medium::None) {
    r = {"not_supported", "no SD slot and no log partition on this board"};
    return 0;
  }
  const char* c = in["confirm"] | "";
  if (strcmp(c, "FORMAT") != 0) {
    r = {"confirmation_required", "formatting deletes all logged data: send {\"confirm\":\"FORMAT\"}"};
    return 0;
  }
  if (!isFlash() && (g_st.state == State::NoCard || g_st.state == State::Ejected)) {
    r = {"conflict", "no card detected (after eject: mount first)"};
    return 0;
  }
  portENTER_CRITICAL(&g_spin);
  const bool busy = g_job.phase == 1 || g_job.phase == 2;
  if (!busy) {
    g_job = Job{};
    g_job.id = kJobBase + ++g_job_seq;
    g_job.phase = 1;
  }
  const uint32_t id = g_job.id;
  portEXIT_CRITICAL(&g_spin);
  if (busy) {
    r = {"busy", "formatting already in progress"};
    return 0;
  }
  return id;
}

bool fillJob(uint32_t id, JsonObject o) {
  portENTER_CRITICAL(&g_spin);
  const Job j = g_job;
  portEXIT_CRITICAL(&g_spin);
  if (id == 0 || id != j.id) return false;
  o["id"] = id;
  o["type"] = isFlash() ? "flash_log_format" : "sd_format";
  o["state"] = j.phase == 3 ? "done" : (j.phase == 2 ? "running" : "queued");
  if (j.phase == 3) {
    JsonObject res = o["result"].to<JsonObject>();
    res["ok"] = j.ok;
    res["message"] = static_cast<const char*>(j.message);
    res["duration_ms"] = j.duration_ms;
  }
  return true;
}

bool validPath(const char* p) {
  if (!p || strncmp(p, "/meterscope/", 12) != 0 || strlen(p) > 60 || strstr(p, "..")) return false;
  for (const char* c = p; *c; ++c)
    if (!isalnum(static_cast<unsigned char>(*c)) && !strchr("/._-", *c)) return false;
  return true;
}

Result listFiles(const char* dir, JsonObject o) {
  if (!mounted()) return {"unavailable", "log medium not mounted"};
  if (!dir || !*dir) dir = "/meterscope";
  if (strcmp(dir, "/meterscope") != 0 && !validPath(dir)) return {"invalid_argument", "dir: below /meterscope"};
  Lock l(300);
  if (!l.ok) return {"busy", "log medium busy, retry"};
  char path[72];
  snprintf(path, sizeof(path), "%s%s", g_mount, dir);
  DIR* d = opendir(path);
  if (!d) return {"not_found", "directory not found"};
  o["dir"] = dir;
  JsonArray a = o["entries"].to<JsonArray>();
  size_t n = 0;
  while (struct dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    if (++n > 64) {
      o["truncated"] = true;
      break;
    }
    JsonObject x = a.add<JsonObject>();
    x["name"] = e->d_name;
    char fp[140];
    snprintf(fp, sizeof(fp), "%s/%.64s", path, e->d_name);
    struct stat st;
    const bool ok = stat(fp, &st) == 0;
    x["dir"] = ok && S_ISDIR(st.st_mode);
    if (ok && !S_ISDIR(st.st_mode)) x["size"] = static_cast<uint32_t>(st.st_size);
  }
  closedir(d);
  return {};
}

int readDays(const char* meter_id, DayRow* out, size_t max_rows, uint32_t wait_ms) {
  if (!mounted() || max_rows == 0) return -1;
  Lock l(wait_ms);
  if (!l.ok) return -1;
  // today's running aggregate counts as one row
  const Agg* a = aggFor(meter_id, false);
  const bool has_today = a && a->date;
  const size_t want = has_today ? max_rows - 1 : max_rows;
  size_t n = 0;
  char path[48];
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, meter_id);
  if (FILE* f = fopen(path, "r")) {
    // lines are short (< 80 bytes): read the tail that holds `want` lines
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const long span = static_cast<long>(want + 1) * 80;
    fseek(f, size > span ? size - span : 0, SEEK_SET);
    static char line[128];
    if (size > span) fgets(line, sizeof(line), f);  // partial line
    while (want && fgets(line, sizeof(line), f)) {
      DayRow r;
      if (!parseDayLine(line, r)) continue;
      if (n == want) {  // keep the newest: shift
        memmove(out, out + 1, sizeof(DayRow) * (want - 1));
        n--;
      }
      out[n++] = r;
    }
    fclose(f);
  }
  if (has_today && n < max_rows) rowFromAgg(*a, out[n++]);
  return static_cast<int>(n);
}

int forEachDay(const char* meter_id, DayFn fn, void* ctx, uint32_t wait_ms) {
  if (!mounted() || !fn) return -1;
  Lock l(wait_ms);
  if (!l.ok) return -1;
  int n = 0;
  char path[48];
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, meter_id);
  if (FILE* f = fopen(path, "r")) {
    static char line[128];  // only used under the lock
    DayRow r;
    while (fgets(line, sizeof(line), f))
      if (parseDayLine(line, r)) {
        fn(r, ctx);
        ++n;
      }
    fclose(f);
  }
  if (const Agg* a = aggFor(meter_id, false); a && a->date) {
    DayRow r;
    rowFromAgg(*a, r);
    fn(r, ctx);
    ++n;
  }
  return n;
}

namespace {
// Last line of the daily file (the newest closed day) -> r. False if none.
bool lastDayRow(const char* id, DayRow& r) {
  char path[48];
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, id);
  FILE* f = fopen(path, "r");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  fseek(f, size > 160 ? size - 160 : 0, SEEK_SET);
  char buf[161];
  const size_t n = fread(buf, 1, 160, f);
  buf[n] = 0;
  fclose(f);
  char* end = buf + n;
  while (end > buf && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
  char* start = strrchr(buf, '\n');
  return parseDayLine(start ? start + 1 : buf, r);
}

// Today's consumption per local hour from the running day aggregate. The
// first hour counts from the last value of the previous day in the daily
// file (if there is none: from today's first telegram, "partial").
Result fillHours(const char* id, JsonObject o) {
  Agg a;
  DayRow prev;
  bool has_prev = false;
  {
    Lock l(300);
    if (!l.ok) return {"busy", "log medium busy, retry"};
    const Agg* p = aggFor(id, false);
    if (p) a = *p;
    has_prev = lastDayRow(id, prev) && prev.has_value && (!a.date || prev.date < a.date);
  }
  o["resolution"] = "hour";
  o["unit"] = a.unit;
  o["decimals"] = a.decimals;
  if (!a.date) {
    o["date"] = nullptr;
    o["rows"].to<JsonArray>();
    return {};
  }
  char d[16];
  fmtDate(a.date, d, sizeof(d));
  o["date"] = d;
  if (has_prev) {
    fmtDate(prev.date, d, sizeof(d));
    o["base_date"] = d;  // day of the starting value (yesterday, or earlier after a gap)
  } else {
    o["partial"] = true;
  }
  uint32_t today = 0;
  struct tm lt = {};
  const bool now_ok = todayLocal(today) && net::localTime(lt);
  const int last_hour = now_ok && today == a.date ? lt.tm_hour : 23;
  o["total"] = a.has_value ? roundTo(a.last - (has_prev ? prev.last : a.first), a.decimals) : 0;
  JsonArray rows = o["rows"].to<JsonArray>();
  bool have = has_prev || a.has_value;
  double ref = has_prev ? prev.last : a.first;
  for (int h = 0; h <= last_hour; ++h) {
    JsonObject x = rows.add<JsonObject>();
    x["hour"] = h;
    x["telegrams"] = a.hvals[h];
    if (!a.hvals[h] || !have) {
      x["consumption"] = nullptr;
      continue;
    }
    const double v = a.first + a.hdelta[h];
    x["last"] = roundTo(v, a.decimals);
    x["consumption"] = roundTo(v - ref, a.decimals);
    ref = v;
  }
  return {};
}
}  // namespace

Result fillHistory(const char* meter_id, const char* resolution, uint32_t count, JsonObject o) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return {"invalid_argument", "meter_id"};
  if (!mounted()) return {"unavailable", "log medium not mounted: the history is kept on the SD card or in the flash log"};
  const bool monthly = resolution && !strcmp(resolution, "month");
  const bool hourly = resolution && !strcmp(resolution, "hour");
  if (resolution && *resolution && !monthly && !hourly && strcmp(resolution, "day") != 0)
    return {"invalid_argument", "resolution: hour|day|month"};
  o["meter_id"] = id;
  if (hourly) return fillHours(id, o);
  o["resolution"] = monthly ? "month" : "day";
  if (!monthly) {
    if (count == 0) count = 31;
    if (count > kMaxHistoryRows - 1) count = kMaxHistoryRows - 1;
    std::unique_ptr<DayRow[]> rows(new (std::nothrow) DayRow[count + 1]);
    if (!rows) return {"low_memory", "not enough memory, retry"};
    const int n = readDays(id, rows.get(), count + 1);
    if (n < 0) return {"busy", "log medium busy, retry"};
    JsonArray a = o["rows"].to<JsonArray>();
    const char* unit = "";
    uint8_t dec = 0;
    for (int i = 0; i < n; ++i) {
      if (rows[i].unit[0]) unit = rows[i].unit;
      if (rows[i].decimals > dec) dec = rows[i].decimals;
    }
    o["unit"] = unit;
    o["decimals"] = dec;
    // the first row only serves as the starting point if there are more than `count`
    const int start = n > static_cast<int>(count) ? 1 : 0;
    for (int i = start; i < n; ++i) {
      const DayRow& r = rows[i];
      JsonObject x = a.add<JsonObject>();
      char d[16];
      fmtDate(r.date, d, sizeof(d));
      x["date"] = d;
      x["telegrams"] = r.telegrams;
      if (r.today) x["today"] = true;
      if (!r.has_value) {
        x["last"] = nullptr;
        x["consumption"] = nullptr;
        continue;
      }
      x["last"] = roundTo(r.last, dec);
      // consumption: since the last value of the previous row with a value
      int p = i - 1;
      while (p >= 0 && !rows[p].has_value) --p;
      if (p >= 0) {
        x["consumption"] = roundTo(r.last - rows[p].last, dec);
        struct tm a1 = {}, b1 = {};
        a1.tm_year = rows[p].date / 10000 - 1900; a1.tm_mon = rows[p].date / 100 % 100 - 1; a1.tm_mday = rows[p].date % 100;
        b1.tm_year = r.date / 10000 - 1900; b1.tm_mon = r.date / 100 % 100 - 1; b1.tm_mday = r.date % 100;
        a1.tm_hour = b1.tm_hour = 12;
        const long days = lround(difftime(net::localMakeTime(b1), net::localMakeTime(a1)) / 86400.0);
        if (days > 1) x["gap_days"] = days - 1;  // consumption spans days without telegrams
      } else {
        x["consumption"] = roundTo(r.last - r.first, dec);
        x["partial"] = true;  // first day: only from its first telegram
      }
    }
    return {};
  }
  // monthly: walk the whole daily file once, sum consumption per month
  if (count == 0) count = 12;
  if (count > 36) count = 36;
  struct Month { uint32_t ym; double cons; uint32_t days, telegrams; bool partial; };
  std::unique_ptr<Month[]> months(new (std::nothrow) Month[37]);
  if (!months) return {"low_memory", "not enough memory, retry"};
  size_t nm = 0;
  char unit[8] = "";
  uint8_t dec = 0;
  {
    Lock l(500);
    if (!l.ok) return {"busy", "log medium busy, retry"};
    char path[48];
    snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, id);
    FILE* f = fopen(path, "r");
    bool have_prev = false;
    double prev = 0;
    auto add = [&](const DayRow& r) {
      if (r.unit[0]) strlcpy(unit, r.unit, sizeof(unit));
      if (r.decimals > dec) dec = r.decimals;
      const uint32_t ym = r.date / 100;
      if (nm == 0 || months[nm - 1].ym != ym) {
        if (nm == 37) {
          memmove(months.get(), months.get() + 1, sizeof(Month) * 36);
          nm--;
        }
        months[nm++] = Month{ym, 0, 0, 0, !have_prev};
      }
      Month& m = months[nm - 1];
      m.days++;
      m.telegrams += r.telegrams;
      if (r.has_value) {
        m.cons += have_prev ? r.last - prev : r.last - r.first;
        prev = r.last;
        have_prev = true;
      }
    };
    if (f) {
      static char line[128];
      DayRow r;
      while (fgets(line, sizeof(line), f))
        if (parseDayLine(line, r)) add(r);
      fclose(f);
    }
    if (const Agg* a = aggFor(id, false); a && a->date) {
      DayRow r;
      rowFromAgg(*a, r);
      add(r);
    }
  }
  o["unit"] = unit;
  o["decimals"] = dec;
  JsonArray a = o["rows"].to<JsonArray>();
  for (size_t i = nm > count ? nm - count : 0; i < nm; ++i) {
    JsonObject x = a.add<JsonObject>();
    char m[16];
    snprintf(m, sizeof(m), "%04lu-%02lu", static_cast<unsigned long>(months[i].ym / 100),
             static_cast<unsigned long>(months[i].ym % 100));
    x["month"] = m;
    x["consumption"] = roundTo(months[i].cons, dec);
    x["days"] = months[i].days;
    x["telegrams"] = months[i].telegrams;
    if (months[i].partial) x["partial"] = true;
  }
  return {};
}

// ---- configuration backup (D65) ------------------------------------------------------
void fillSettings(JsonObject o) {
  const Settings s = settings();
  o["logging"] = s.logging;
  o["raw_hex"] = s.raw;
  o["retention_months"] = s.retention_months;
  o["flush_minutes"] = s.flush_minutes;
}

int dayExportChunk(const char* meter_id, uint32_t& offset, char* buf, size_t cap, uint32_t wait_ms) {
  char id[9];
  if (!mounted() || cap < 256 || !meter_id || !scanner::normaliseMeterId(meter_id, id)) return -1;
  Lock l(wait_ms);
  if (!l.ok) return -1;
  char path[48];
  snprintf(path, sizeof(path), "%s/meterscope/daily/%s.csv", g_mount, id);
  FILE* f = fopen(path, "r");
  if (!f) return errno == ENOENT ? 0 : -1;  // SD: the only file slot may be in use
  size_t n = 0;
  if (fseek(f, static_cast<long>(offset), SEEK_SET) == 0) n = fread(buf, 1, cap - 1, f);
  fclose(f);
  if (n == cap - 1) {  // cut after the last complete line
    while (n > 0 && buf[n - 1] != '\n') --n;
    if (n == 0) {  // one line longer than the buffer: not a day line, skip it
      buf[0] = 0;
      offset += static_cast<uint32_t>(cap - 1);
      return 1;
    }
  }
  buf[n] = 0;
  offset += static_cast<uint32_t>(n);
  return static_cast<int>(n);
}

namespace {
char g_imp_id[9] = "";

void impPath(char* out, size_t cap, const char* id, const char* ext) {
  snprintf(out, cap, "%s/meterscope/daily/%s.%s", g_mount, id, ext);
}

// Copies the day lines of `src` (from byte 0) to the end of `dst`, keeping a
// line if keep(date) says so. Only one file is open at a time (SD: one FatFs
// file slot). Returns false on a write error.
template <typename Keep>
bool copyDays(const char* src, const char* dst, char* buf, size_t cap, Keep keep, uint32_t& copied) {
  long off = 0;
  for (;;) {
    FILE* f = fopen(src, "r");
    if (!f) return errno == ENOENT;
    size_t n = 0;
    if (fseek(f, off, SEEK_SET) == 0) n = fread(buf, 1, cap - 1, f);
    fclose(f);
    if (n == 0) return true;
    size_t end = n;
    if (n == cap - 1) {
      while (end > 0 && buf[end - 1] != '\n') --end;
      if (end == 0) end = n;  // overlong line: dropped below (no date)
    }
    off += static_cast<long>(end);
    buf[end] = 0;
    // filter in place: keep whole lines
    size_t w = 0;
    for (char* line = buf; *line;) {
      char* nl = strchr(line, '\n');
      const size_t len = nl ? static_cast<size_t>(nl - line + 1) : strlen(line);
      const uint32_t d = parseDate(line);
      if (d && keep(d)) {
        memmove(buf + w, line, len);
        w += len;
        if (buf[w - 1] != '\n') buf[w++] = '\n';  // last line of a file without line end
        ++copied;
      }
      line += len;
    }
    if (w) {
      FILE* o = fopen(dst, "a");
      if (!o) return false;
      const bool ok = fwrite(buf, 1, w, o) == w;
      if (fclose(o) != 0 || !ok) return false;
    }
  }
}
}  // namespace

Result dayImportBegin(const char* meter_id) {
  char id[9];
  if (!meter_id || !scanner::normaliseMeterId(meter_id, id)) return {"invalid_argument", "meter id"};
  if (!mounted()) return {"unavailable", "no log medium"};
  Lock l(5000);
  if (!l.ok) return {"busy", "log medium busy"};
  char path[56];
  snprintf(path, sizeof(path), "%s/meterscope/daily", g_mount);
  if (!ensureDir(path)) return {"io_error", "daily directory missing"};
  impPath(path, sizeof(path), id, "imp");
  remove(path);
  strlcpy(g_imp_id, id, sizeof(g_imp_id));
  return {};
}

Result dayImportAppend(const char* lines) {
  if (!g_imp_id[0]) return {"conflict", "no history import started"};
  if (!mounted()) return {"unavailable", "no log medium"};
  Lock l(5000);
  if (!l.ok) return {"busy", "log medium busy"};
  closeOpen();  // SD: free the only file slot (flash: writes the staged lines)
  char path[56];
  impPath(path, sizeof(path), g_imp_id, "imp");
  FILE* f = fopen(path, "a");
  if (!f) return {"io_error", "import file could not be opened"};
  bool ok = true;
  for (const char* p = lines; *p && ok;) {
    const char* nl = strchr(p, '\n');
    const size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
    char line[128];
    if (len > 0 && len < sizeof(line)) {
      memcpy(line, p, len);
      line[len] = 0;
      DayRow r;
      char probe[128];
      strlcpy(probe, line, sizeof(probe));
      if (parseDayLine(probe, r)) ok = fputs(line, f) >= 0 && fputc('\n', f) != EOF;
    }
    p += nl ? len + 1 : len;
  }
  ok = fclose(f) == 0 && ok;
  return ok ? Result{} : Result{"io_error", "import file write failed"};
}

void dayImportAbort() {
  if (!g_imp_id[0]) return;
  if (mounted()) {
    Lock l(5000);
    if (l.ok) {
      char path[56];
      impPath(path, sizeof(path), g_imp_id, "imp");
      remove(path);
    }
  }
  g_imp_id[0] = 0;
}

Result dayImportCommit(uint32_t& added, uint32_t& kept) {
  added = kept = 0;
  if (!g_imp_id[0]) return {"conflict", "no history import started"};
  if (!mounted()) return {"unavailable", "no log medium"};
  char* buf = static_cast<char*>(malloc(1024));
  if (!buf) return {"low_memory", "no memory for the history import"};
  Lock l(10000);
  if (!l.ok) {
    free(buf);
    return {"busy", "log medium busy"};
  }
  closeOpen();
  char daily[56], imp[56], tmp[56], old[56];
  impPath(daily, sizeof(daily), g_imp_id, "csv");
  impPath(imp, sizeof(imp), g_imp_id, "imp");
  impPath(tmp, sizeof(tmp), g_imp_id, "new");
  impPath(old, sizeof(old), g_imp_id, "old");
  // Oldest day the device has: the first day line of its file, else today's
  // running aggregate, else today (backup days from today on are not taken).
  uint32_t first = 0;
  if (FILE* f = fopen(daily, "r")) {
    char line[128];
    while (!first && fgets(line, sizeof(line), f)) first = parseDate(line);
    fclose(f);
  }
  uint32_t cutoff = first;
  if (!cutoff)
    if (const Agg* a = aggFor(g_imp_id, false); a && a->date) cutoff = a->date;
  uint32_t today = 0;
  if (todayLocal(today) && (!cutoff || today < cutoff)) cutoff = today;
  remove(tmp);
  bool ok = false;
  if (FILE* f = fopen(tmp, "w")) {
    ok = fputs(kDayHeader, f) >= 0;
    ok = fclose(f) == 0 && ok;
  }
  uint32_t last = 0;
  ok = ok && copyDays(imp, tmp, buf, 1024,
                      [&](uint32_t d) {
                        if ((cutoff && d >= cutoff) || d <= last) return false;  // device's own days win; sorted, no doubles
                        last = d;
                        return true;
                      },
                      added);
  ok = ok && copyDays(daily, tmp, buf, 1024, [](uint32_t) { return true; }, kept);
  free(buf);
  Result r;
  if (!ok) {
    r = {"io_error", "history import: write failed (medium full?)"};
  } else if (added > 0) {
    // FAT cannot rename onto an existing name: old file aside, new one in place.
    remove(old);
    const bool had = rename(daily, old) == 0;
    if (rename(tmp, daily) != 0) {
      if (had) rename(old, daily);
      r = {"io_error", "history import: rename failed"};
    } else {
      remove(old);
    }
  }
  remove(tmp);
  remove(imp);
  g_imp_id[0] = 0;
  return r;
}

namespace {
// One day line with first/last moved by delta (micro units). which: 1 = last
// only, 2 = both. Keeps the decimals (at least those of delta).
void shiftLine(const DayRow& r, int which, int64_t delta_u, char* out, size_t cap) {
  char d[16], fv[24] = "", lv[24] = "";
  fmtDate(r.date, d, sizeof(d));
  if (r.has_value) {
    const double dd = static_cast<double>(delta_u) / scanner::kMicro;
    uint8_t dec = r.decimals;
    const uint8_t od = static_cast<uint8_t>(scanner::microDecimals(delta_u));
    if (od > dec) dec = od;
    snprintf(fv, sizeof(fv), "%.*f", dec, which == 2 ? r.first + dd : r.first);
    snprintf(lv, sizeof(lv), "%.*f", dec, r.last + dd);
  }
  snprintf(out, cap, "%s;%s;%s;%s;%lu;%.1f;%.1f\n", d, fv, lv, r.unit, static_cast<unsigned long>(r.telegrams),
           r.rssi_min, r.rssi_max);
}
}  // namespace

Result shiftDays(const char* point_id, uint32_t from, int64_t delta_u, uint32_t& shifted) {
  shifted = 0;
  char id[9];
  if (!point_id || !scanner::normaliseMeterId(point_id, id) || !from) return {"invalid_argument", "point id / date"};
  if (!delta_u || !mounted()) return {};  // nothing recorded here: nothing to shift
  char* buf = static_cast<char*>(malloc(1024 + 1536));
  if (!buf) return {"low_memory", "no memory to correct the daily values"};
  char* out = buf + 1024;
  Lock l(10000);
  if (!l.ok) {
    free(buf);
    return {"busy", "log medium busy"};
  }
  closeOpen();
  // running aggregate of today
  if (Agg* a = aggFor(id, false); a && a->date >= from && a->has_value) {
    const double dd = static_cast<double>(delta_u) / scanner::kMicro;
    if (a->date > from) a->first += dd;
    a->last += dd;
    const uint8_t od = static_cast<uint8_t>(scanner::microDecimals(delta_u));
    if (od > a->decimals) a->decimals = od;
  }
  char daily[56], tmp[56], old[56];
  impPath(daily, sizeof(daily), id, "csv");
  impPath(tmp, sizeof(tmp), id, "new");
  impPath(old, sizeof(old), id, "old");
  remove(tmp);
  bool ok = false;
  if (FILE* f = fopen(tmp, "w")) {
    ok = fputs(kDayHeader, f) >= 0;
    ok = fclose(f) == 0 && ok;
  }
  long off = 0;
  bool any = false;
  while (ok) {  // one file open at a time (SD: one FatFs file slot)
    FILE* f = fopen(daily, "r");
    if (!f) {
      ok = errno == ENOENT;
      break;
    }
    size_t n = 0;
    if (fseek(f, off, SEEK_SET) == 0) n = fread(buf, 1, 1023, f);
    fclose(f);
    if (n == 0) break;
    size_t end = n;
    if (n == 1023) {
      while (end > 0 && buf[end - 1] != '\n') --end;
      if (end == 0) end = n;
    }
    off += static_cast<long>(end);
    buf[end] = 0;
    size_t w = 0;
    for (char* line = buf; *line;) {
      char* nl = strchr(line, '\n');
      if (nl) *nl = 0;
      DayRow r;
      char probe[128];
      strlcpy(probe, line, sizeof(probe));
      if (parseDayLine(probe, r)) {
        if (r.date >= from && r.has_value) {
          shiftLine(r, r.date > from ? 2 : 1, delta_u, out + w, 1536 - w);
          ++shifted;
        } else {
          snprintf(out + w, 1536 - w, "%s\n", line);
        }
        w += strlen(out + w);
        any = true;
      }
      if (!nl) break;
      line = nl + 1;
    }
    if (w) {
      FILE* o = fopen(tmp, "a");
      if (!o) {
        ok = false;
        break;
      }
      ok = fwrite(out, 1, w, o) == w;
      ok = fclose(o) == 0 && ok;
    }
  }
  free(buf);
  Result r;
  if (!ok) {
    r = {"io_error", "correcting the daily values failed (medium full?)"};
  } else if (any && shifted) {
    remove(old);
    const bool had = rename(daily, old) == 0;
    if (rename(tmp, daily) != 0) {
      if (had) rename(old, daily);
      r = {"io_error", "correcting the daily values: rename failed"};
    } else {
      remove(old);
    }
  }
  remove(tmp);
  return r;
}

}  // namespace storage
