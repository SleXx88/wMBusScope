#pragma once
// WLAN setup over USB for installer pages in the browser (Improv Serial, packet
// format in lib/improv). Runs in the serial task next to the JSON protocol.
//
// The new WLAN is tested and kept without a further confirmation as soon as
// the device is connected: whoever holds the USB cable owns the device. If the
// connection fails the previous network settings stay active.

#include <stddef.h>
#include <stdint.h>

namespace api {

void improvHandle(const uint8_t* packet, size_t n);  // one complete packet
void improvPoll();                                   // results of running actions

}  // namespace api
