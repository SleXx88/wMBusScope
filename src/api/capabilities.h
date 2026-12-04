#pragma once
// Feature report for GET /api/v1/capabilities (PLAN_HARDWARE phase 1).
//
// Every feature carries a state and, unless it is available, a reason in
// plain German for the web UI:
//   available            usable
//   not_built            not part of this firmware (variant/not implemented)
//   no_hardware          hardware missing or not answering (no SD card, no OLED)
//   insufficient_memory  needs more RAM than this board has (e.g. TLS without PSRAM)
//   disabled             switched off by the user or by safe mode
//   error                hardware present but currently faulty (e.g. SD card full)
// Detection and reporting only: no feature changes behaviour because of it.

#include <ArduinoJson.h>

namespace api {

void fillCapabilityFeatures(JsonObject features);
void fillCapabilityHardware(JsonObject hw);
// Memory plan (PLAN_HARDWARE phase 2): planned sizes and what was allocated.
void fillCapabilityResources(JsonObject o);

}  // namespace api
