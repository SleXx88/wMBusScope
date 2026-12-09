#pragma once
// Tariffs for the user's own meters (1.0.0-beta.8, D62): the user enters the
// prices from their own contract; the web UI computes costs and statistics
// from the daily/monthly history (GET /history) and the current reading.
//
//  * Only settings live here, no computation: the firmware has no use for a
//    cost value (no MQTT, no display), the browser has the history anyway.
//  * NVS namespace "ms_cost": one key per meter id (canonical JSON, at most
//    kMaxJson bytes) plus "_g" for the currency. Written only on an explicit
//    save (PUT /costs, PUT /costs/{id}); removing a meter deletes its key.
//  * Never touches the radio or processor tasks; called from API handlers.

#include <ArduinoJson.h>

namespace costs {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

constexpr size_t kMaxTariffs = 4;   // price periods per meter (tariff changes)
constexpr size_t kMaxJson = 700;    // stored canonical JSON per meter

// {"currency": "EUR", "meters": {"<id>": {...}}} for the given (registered)
// meter ids; meters without tariff are left out.
void fill(JsonObject o, const char (*ids)[9], size_t n);
// Global settings: {"currency": "EUR"} (three capital letters).
Result applyGlobal(JsonObjectConst in);
// One meter (the caller checks that it is an own meter, D10): validated,
// stored canonically. {"clear": true} removes it.
Result applyMeter(const char* meter_id, JsonObjectConst in, JsonObject out);
// Called after a meter was removed from the whitelist.
void forget(const char* meter_id);

}  // namespace costs
