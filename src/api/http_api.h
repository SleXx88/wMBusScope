#pragma once
// HTTP API (/api/v1), WebSocket live stream (/ws/live) and static web UI.
//
// Runs entirely in the AsyncTCP task (core 0) plus a small publisher task
// (core 0, low priority). Nothing here touches the radio directly; radio
// changes go through the radio command queue via api::dispatch.

namespace api {

void httpBegin();  // call after LittleFS and the network manager are up

}  // namespace api
