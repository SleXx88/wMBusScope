#pragma once
// Transport-independent application commands used by the serial NDJSON
// protocol and the HTTP API (/api/v1). One implementation, one validation.

#include <ArduinoJson.h>

#include "scanner/telegram_store.h"

namespace api {

enum class Transport : uint8_t { Serial, Http };

struct CmdError {
  const char* code = nullptr;     // nullptr = success
  const char* message = nullptr;
};

// Serialises access to the command layer (static snapshot buffers) across the
// serial task, the HTTP task and the live publisher. Recursive.
struct Guard {
  Guard();
  ~Guard();
};

// Allocate the page buffers (sizes from the memory plan). Once, in setup().
void commandsBegin();

// Execute `cmd` with `args`, fill `data`. Returns error info (code==nullptr on
// success). Must be called with a Guard held. `accepted` is set when the
// command started an asynchronous job (HTTP 202).
CmdError dispatch(const char* cmd, JsonObjectConst args, JsonObject data, Transport t, bool* accepted = nullptr);

// Telegram JSON representation (schema_version 1). Guard required.
// with_values: add the named value list ("values"); only for single
// telegrams (heap: up to ~4 KB more JSON per telegram).
// with_records = false: no data record list (GET /telegrams?records=0; the UI
// loads the detail via GET /telegrams/{seq}).
// with_decoded = false: header fields and raw HEX only, no decryption and no
// interpreted values (WebSocket events, ~0.9 KB instead of ~1.5 KB; PLAN_HARDWARE 0.7).
void fillTelegram(JsonObject o, const scanner::TelegramRecord& r, bool with_values = false, bool with_records = true,
                  bool with_decoded = true);

bool streamEnabled();
void scheduleRestart(uint32_t delay_ms);

// Counters of the API layer.
struct ApiCounters {
  uint32_t http_requests;
  uint32_t http_errors;
  uint32_t auth_failures;
  uint32_t rate_limited;
  uint32_t ws_events_sent;
  uint32_t ws_events_dropped;
  uint32_t ws_clients;
  uint32_t low_memory_rejects;
};
ApiCounters& apiCounters();

}  // namespace api
