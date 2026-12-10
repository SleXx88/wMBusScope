#pragma once
// Configuration backup and restore (D65).
//
// A backup is a text file of JSON lines, one line per area: header, own
// meters, tariffs, radio, display/LED, system, MQTT, mail, hardware, network,
// optionally the daily history of the own meters, and an end line with the
// line count. Without a passphrase it holds no secrets at all; with a
// passphrase it is encrypted (backup_crypto.h) and also holds the AES keys of
// the meters and the WLAN, MQTT and mail passwords. AES keys never leave the
// device in any other form.
//
// Hardware-specific settings (display, LED and button pins, the wiring of
// self-built hardware) are in a separate "hardware" line and are only applied
// on the same board type; the general settings move to any board (for example
// from a LILYGO T3 to a Heltec V4). The radio profile is only taken if the
// radio chip of the new device receives it; hostname and AP name of the
// previous device are not taken over when they are its defaults.
//
// Everything runs as a job in its own low-priority task on core 0; the radio
// is never stopped. Files on the log medium (SD or flash) are opened one at a
// time (SD: one FatFs file slot). A restore checks the whole file first (the
// tag of the encrypted file, all lines and the end line of a plain one) and
// only then applies anything; the network comes last.
//
// MAINTENANCE: every new setting must be added to export AND restore here
// (and to docs/API.md "Konfigurationsbackup"), see docs/dev/DECISIONS.md D65.

#include <ArduinoJson.h>
#include <memory>
#include <stddef.h>
#include <stdint.h>

namespace backup {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

constexpr int kSchema = 1;

void begin();
// Arduino loop task: removes old results and uploads.
void loopOnce(uint32_t now_ms);

// GET /backup: medium, size limits, uploaded file, last export.
void fillStatus(JsonObject o);

// Jobs (one at a time). Ids are returned for GET /jobs/{id}.
// export:  {"passphrase": "...", "history": bool}  (passphrase = encrypted, with secrets)
// inspect: {"passphrase": "..."}                     (uploaded file)
// restore: {"passphrase": "...", "sections": [...], "confirm": "RESTORE"}
uint32_t startExport(JsonObjectConst in, Result& r);
uint32_t startInspect(JsonObjectConst in, Result& r);
uint32_t startRestore(JsonObjectConst in, Result& r);
bool fillJob(uint32_t id, JsonObject o);
// Forget the uploaded file.
Result discardUpload();

// Upload of a backup file (web server task), in order; owner = request.
Result uploadBegin(const void* owner, size_t total);
Result uploadWrite(const void* owner, const uint8_t* data, size_t len);
Result uploadEnd(const void* owner, JsonObject out);
void uploadAbort(const void* owner);

// Download of a finished export (job id).
struct Download {
  bool in_file = false;
  char path[48] = {0};                 // on storage::fs()
  std::shared_ptr<uint8_t> ram;        // in RAM otherwise
  size_t size = 0;
  char filename[96] = {0};
  const char* mime = "application/octet-stream";
};
Result download(uint32_t id, Download& out);

}  // namespace backup
