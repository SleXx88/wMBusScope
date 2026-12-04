#pragma once
// Bounded in-RAM ring of redacted system log lines (for /api/v1/logs and the
// serial "logs" command). Callers must never pass secrets; the API layer adds
// no further information. Fixed memory: kLogLines x kLogLineLen.

#include <stddef.h>
#include <stdint.h>

namespace core {

constexpr size_t kLogLines = 48;
constexpr size_t kLogLineLen = 120;

struct LogEntry {
  uint32_t seq;
  uint32_t uptime_ms;
  char level[6];
  char msg[kLogLineLen];
};

void logRingAdd(const char* level, const char* msg);
// Copy entries with seq > after_seq (oldest first), up to cap. Returns count.
size_t logRingQuery(uint32_t after_seq, LogEntry* out, size_t cap);
uint32_t logRingNewest();

}  // namespace core
