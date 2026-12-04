#include "log_ring.h"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

namespace core {

namespace {
LogEntry g_ring[kLogLines];
uint32_t g_next = 1;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

void logRingAdd(const char* level, const char* msg) {
  LogEntry e;
  e.uptime_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
  strlcpy(e.level, level ? level : "info", sizeof(e.level));
  strlcpy(e.msg, msg ? msg : "", sizeof(e.msg));
  portENTER_CRITICAL(&g_mux);
  e.seq = g_next++;
  g_ring[e.seq % kLogLines] = e;
  portEXIT_CRITICAL(&g_mux);
}

uint32_t logRingNewest() {
  portENTER_CRITICAL(&g_mux);
  const uint32_t n = g_next - 1;
  portEXIT_CRITICAL(&g_mux);
  return n;
}

size_t logRingQuery(uint32_t after_seq, LogEntry* out, size_t cap) {
  size_t n = 0;
  portENTER_CRITICAL(&g_mux);
  const uint32_t newest = g_next - 1;
  const uint32_t oldest = newest >= kLogLines ? newest - kLogLines + 1 : 1;
  for (uint32_t s = after_seq + 1 > oldest ? after_seq + 1 : oldest; s <= newest && n < cap; ++s)
    out[n++] = g_ring[s % kLogLines];
  portEXIT_CRITICAL(&g_mux);
  return n;
}

}  // namespace core
