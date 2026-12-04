#pragma once
// Heap dip recorder (0.9.17, after the T3 fell to ~3 KB free under repeated
// web UI loads). A 5 ms esp_timer samples the free internal 8-bit heap; while
// it is below kDipThreshold the lowest sample is kept together with what the
// web server was doing at that moment (last activities, JSON responses in
// flight, WebSocket clients). The last kDips dips are kept for /diagnostics.
//
// Cost: one heap_caps_get_free_size() per 5 ms in the esp_timer task (a few
// microseconds), a short spinlock in note(). Never touches the radio path.

#include <ArduinoJson.h>
#include <stdint.h>

namespace heapwatch {

void begin();
// Record an activity of the web server (name must be a string literal or
// otherwise static). Called from the async_tcp and ws_pub tasks.
void note(const char* what);
// Gauges sampled with a dip.
void setJsonInFlight(uint8_t n);
void setWsClients(uint8_t n);
void fill(JsonObject o);

}  // namespace heapwatch
