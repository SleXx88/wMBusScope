#pragma once
// Tariffs and costs of the user's own meters (1.0.0, D62/D64). Keyed by the
// measuring point (D67): `meter_id` parameters below are point ids, so a
// tariff stays when the physical meter is replaced: the user enters
// the prices from their own contract, the firmware computes the costs from
// the recorded daily values (storage::forEachDay) and the current reading.
// One computation for the web UI (GET /costs), MQTT/Home Assistant and the
// e-mail reports, so all three show the same figures.
//
//  * NVS namespace "ms_cost": one key per meter id (canonical JSON, at most
//    kMaxJson bytes) plus "_g" for the currency. Written only on an explicit
//    save (PUT /costs, PUT /costs/{id}); removing a meter deletes its key.
//  * summarize() reads the daily file of one meter once (log lock, no
//    allocation in the radio path). Called from the HTTP/serial handlers, the
//    MQTT task (at most every 5 min per meter) and the mail report; never
//    from the radio or processor tasks.
//  * An estimate from radio readings, not a bill: days without reception are
//    not estimated, their consumption counts on the next day with reception.

#include <ArduinoJson.h>

#include "cost_calc.h"
#include <math.h>
#include <stdint.h>
#include <time.h>

namespace costs {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

constexpr size_t kMaxJson = 700;    // stored canonical JSON per meter

// Change counter of the tariffs (MQTT re-publishes on change).
uint32_t generation();
// Computes the summary of one own meter; `reading` = current meter value in
// the unit of the recorded values (NAN if unknown). False = no tariff.
bool summarize(const char* meter_id, double reading, Summary& s);
// Summary as JSON (API, MQTT state topic); money rounded to 2 decimals.
void fillSummary(JsonObject o, const Summary& s);
// Cost of `cons` units consumed between two moments (mail reports): the
// prices of the days in between, consumption spread evenly, fixed fee per
// day. False = no tariff.
bool periodCost(const char* meter_id, double cons, time_t from_utc, time_t to_utc, double& out, char currency[4]);
// Display symbol of a currency code ("€" for EUR, else the code).
const char* currencySymbol(const char* code);

// {"currency": "EUR", "meters": {"<id>": {..., "summary": {...}}}} for the
// given (registered) meter ids, the keys of their measuring points (tariff
// and daily values, D67) and their current readings (NAN if none); meters
// without tariff are left out.
void fill(JsonObject o, const char (*ids)[9], const char (*keys)[9], const double* readings, size_t n);
// Global settings: {"currency": "EUR"} (three capital letters).
Result applyGlobal(JsonObjectConst in);
// One meter (the caller checks that it is an own meter, D10): validated,
// stored canonically. {"clear": true} removes it.
Result applyMeter(const char* meter_id, JsonObjectConst in, JsonObject out);
// Configuration backup (D65): the stored settings of one meter in the
// applyMeter() form (false = no tariff), and the currency.
bool exportMeter(const char* meter_id, JsonObject out);
void exportCurrency(char out[4]);
// Called after a meter was removed from the whitelist.
void forget(const char* meter_id);

}  // namespace costs
