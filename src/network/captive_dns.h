#pragma once
// DNS of the open setup WLAN (D51): every name leads to the device, so that
// phones open the setup page by themselves. Answers in lib/netutil.
//
// A file of its own because of <lwip/sockets.h>: it redefines INADDR_NONE as
// 255.255.255.255, and WiFi.config(INADDR_NONE, ...) then sets that as a fixed
// address instead of DHCP (found on hardware 2026-12-07).

#include <stdint.h>

namespace net {

bool captiveDnsStart(uint32_t ip);  // network order, only this interface
void captiveDnsPoll();              // answers waiting queries, never blocks
void captiveDnsStop();

}  // namespace net
