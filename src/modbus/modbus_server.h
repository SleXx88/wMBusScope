#pragma once
// Modbus TCP server (D68): the readings of the user's own measuring points
// for building automation (BMS/DDC controllers, PLCs, SCADA). Read only.
//
//  * Off by default. When switched on, one low-priority task on core 0
//    (next to WiFi/lwIP, like MQTT) serves up to 4 connections with lwIP
//    sockets; the radio and processor tasks never call into this module.
//    Values are refreshed from the meter snapshot about once per second,
//    daily consumption from the recorded daily values at most once a minute.
//  * Only measuring points on the whitelist (D10). Every point has a fixed
//    slot (1..16, register block (slot-1)*100), stored in NVS "ms_mb" by its
//    stable point id (D67): deleting a meter does not move the others.
//  * Modbus has no authentication: optional list of allowed client
//    addresses, connections over the open setup WLAN are refused, writes are
//    answered with "illegal function".
//  * Register map and encoding: modbus_map.h. Documentation: docs/modbus.md.

#include <ArduinoJson.h>

namespace modbus {

struct Result {
  const char* code = nullptr;  // nullptr = ok
  const char* message = nullptr;
};

// Load the settings and slot assignment; starts the task if enabled.
// Call after net::begin() and scanner::metersBegin().
void begin();

// Settings, state, register layout and the measuring points with their
// slots (with live values while the server runs).
void fillStatus(JsonObject o);

// Validate and store a change: enabled, port, word_order ("high_first" |
// "low_first"), max_clients (1..4), stale_minutes (1..1440), allow (string
// with up to 4 IPv4 addresses or networks a.b.c.d/n, "" = every client),
// slots ({"<point id>": 1..16}, complete or partial assignment).
Result applyConfig(JsonObjectConst in);

// Configuration backup (D65), in the applyConfig() form.
void fillBackup(JsonObject o);

bool enabled();
// disabled | waiting_network | listening | error
const char* stateString();

}  // namespace modbus
