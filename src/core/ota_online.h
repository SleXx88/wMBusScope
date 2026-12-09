#pragma once
// Online update (D59): looks for a newer firmware on the installer page
// (GitHub Pages, file update.json written by tools/make_installer.py) and, on
// request, downloads the image for this board and installs it through the
// same path as an upload (ota::start/write/finish: board check, maintenance
// state, rollback after a failed start).
//
//  * Optional: the automatic check can be switched off; without internet
//    everything else works as before. The device only contacts MS_UPDATE_URL.
//  * Check every 12 h (first one a few minutes after the WLAN connects, with a
//    random offset per device). A manual check is always possible.
//  * Installing needs a click (web, CLI, Home Assistant) unless automatic
//    installation is switched on: then once per night at the chosen hour,
//    only with synchronised clock, never a version that was rolled back.
//  * HTTPS with certificate check against the embedded CA bundle; the SHA-256
//    of the download must match update.json. No signature: a compromised
//    release account could still ship a firmware.
//  * Network work runs in the Arduino loop task (like the mail client), never
//    in parallel with a mail being sent. A TLS session needs ~45 KB internal
//    RAM (16 KB in + 16 KB out buffer in this mbedTLS build); boards without
//    PSRAM may not have it, then the check reports low memory. The radio only
//    stops while the image is written (ota maintenance state).

#include <ArduinoJson.h>
#include <stdint.h>

#ifndef MS_UPDATE_URL
#define MS_UPDATE_URL "https://slexx88.github.io/wMBusScope/"
#endif

namespace ota_online {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

void begin();
// Arduino loop task: schedule checks, start the worker, automatic install.
void loopOnce(uint32_t now_ms);
// The worker runs (TLS session open or download).
bool busy();

// "online" object of GET /api/v1/system/update
void fill(JsonObject o);
// check, beta, auto_install, auto_hour (all optional)
Result applySettings(JsonObjectConst in);
Result requestCheck();
Result requestInstall();

// For MQTT (Home Assistant update entity) and the display.
struct Summary {
  bool available = false;       // newer version for this board, allowed by the beta setting
  char latest[32] = "";         // newest known version ("" = unknown)
  char release_url[96] = "";
  bool in_progress = false;     // download or writing
  int percent = -1;
  uint32_t gen = 0;             // changes whenever the above changes
};
Summary summary();

// Semantic version order (-1, 0, 1); pre-releases before the release.
int compareVersions(const char* a, const char* b);

}  // namespace ota_online
