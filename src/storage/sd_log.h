#pragma once
// Logging of the user's own telegrams, daily history, export. Medium: the SD
// card on boards with a slot, otherwise the LittleFS partition "mslog" in the
// internal flash if the partition table has one (written in blocks, see
// flush_minutes; telegrams wait in the RAM ring until then).
//
//  * Runs in the Arduino loop task (priority 1, below the radio (20) and the
//    processor (10)), see loopOnce(). The radio and processor tasks never call
//    into this module: it reads the RAM telegram ring (copy-out, short lock)
//    like the WebSocket publisher. A slow or missing card never stops the
//    scanner; telegrams that leave the ring before they were written are
//    counted (records_missed), never silently dropped.
//  * Separate SPI bus (HSPI) from the radio (VSPI) on the supported boards.
//  * Only whitelisted meters are ever written (user decision D10/D12).
//  * Formatting only on explicit request with confirmation (CLAUDE.md §6).
//
// Layout on the card (FAT, mount point /sd):
//   /meterscope/tel/<id>/<YYYY-MM>.csv   one line per telegram (local month)
//   /meterscope/tel/<id>/unsynced.csv    telegrams without NTP time
//   /meterscope/daily/<id>.csv           one line per local day

#include <ArduinoJson.h>
#include <FS.h>

namespace storage {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

void begin();
// Called from the Arduino loop task; does its work at most once per second.
void loopOnce();

// Card state, settings, counters.
void fillStatus(JsonObject o);
// Short state: not_in_profile|no_card|no_filesystem|mounted|full|error|ejected|formatting
const char* stateString();
bool mounted();
// Logging switch from the settings (for /capabilities).
bool loggingEnabled();
uint64_t freeBytes();  // last measured free space (0 if not mounted)
// "sd" | "flash" | "none"
const char* medium();
// Flash: write the telegrams waiting in the RAM ring at the next tick
// (before a restart). No effect on SD (written continuously).
void requestFlush();
// Card missing/failed/full while logging is enabled (for alerts).
bool problem(const char** why);

// Settings: logging (bool), raw_hex (bool), retention_months (0..120, 0 = keep),
// flush_minutes (1..60, flash only).
Result applyConfig(JsonObjectConst in);
// "mount" (try again / after eject) | "eject" (safe removal, SD only) |
// "flush" (write waiting telegrams now, flash)
Result action(const char* a);
// Format the card (FAT32/FAT16), deletes everything. Requires
// {"confirm": "FORMAT"}. Asynchronous job, returns id (0 on error).
uint32_t startFormat(JsonObjectConst in, Result& r);
bool fillJob(uint32_t id, JsonObject o);

// Directory listing below /meterscope (dir relative to the card root).
Result listFiles(const char* dir, JsonObject o);
// Path check for downloads: below /meterscope, no "..", safe characters.
bool validPath(const char* path);
fs::FS& fs();

// ---- daily history ---------------------------------------------------------
struct DayRow {
  uint32_t date = 0;       // local date YYYYMMDD
  double first = 0, last = 0;
  uint8_t decimals = 0;
  bool has_value = false;
  bool today = false;      // running aggregate of the current day (RAM)
  uint32_t telegrams = 0;
  float rssi_min = 0, rssi_max = 0;
  char unit[8] = {0};
};
// The newest `max_rows` days of one meter, oldest first, including today's
// running aggregate. Returns the count, or -1 if no card / busy / not found.
int readDays(const char* meter_id, DayRow* out, size_t max_rows, uint32_t wait_ms = 300);
// Every day row of one meter, oldest first, today's running aggregate last,
// passed to fn while the log lock is held (fn must be quick and must not
// call back into storage). Used for the costs (costs::summarize). Returns
// the number of rows, or -1 if no log medium / busy.
using DayFn = void (*)(const DayRow& r, void* ctx);
int forEachDay(const char* meter_id, DayFn fn, void* ctx, uint32_t wait_ms = 500);
// API: daily (days 1..100) or monthly (months 1..36) consumption.
Result fillHistory(const char* meter_id, const char* resolution, uint32_t count, JsonObject o);

// ---- configuration backup (D65) ----------------------------------------------
// Logging settings in the PUT /storage form (logging, raw_hex,
// retention_months, flush_minutes).
void fillSettings(JsonObject o);
// Raw day lines of one meter (the CSV header included, the reader skips it)
// from byte `offset` on, complete lines only, NUL terminated, into buf
// (cap >= 256). Advances offset. Returns the byte count, 0 at the end (or no
// file), -1 if there is no log medium or it is busy (retry).
int dayExportChunk(const char* meter_id, uint32_t& offset, char* buf, size_t cap, uint32_t wait_ms = 1000);
// Restore of the daily history of one own meter: begin, append the lines of
// the backup (oldest first, any number of calls), commit. Commit puts the
// days that are older than the oldest day already on this device in front of
// them; days the device has itself stay unchanged (D65). Only one import at a
// time; begin() discards an unfinished one.
Result dayImportBegin(const char* meter_id);
Result dayImportAppend(const char* lines);  // newline separated day lines
Result dayImportCommit(uint32_t& added, uint32_t& kept);
void dayImportAbort();

// Measuring point (D67): after the readings of the latest meter change were
// corrected or the change was undone, the recorded values of the point move
// by delta (micro units): days after `from` completely, day `from` itself
// only its last value (it may begin with readings of the old meter), and
// today's running aggregate. No log medium or nothing recorded: ok.
Result shiftDays(const char* point_id, uint32_t from, int64_t delta_u, uint32_t& shifted);

}  // namespace storage
