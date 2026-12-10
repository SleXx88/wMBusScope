#pragma once
// Device secrets: API token and setup-AP password.
//
// Both are generated randomly (esp_random, hardware RNG while RF is on) on the
// first boot and stored in NVS namespace "ms_auth". NVS is NOT encrypted on
// this board: anyone with physical access to the flash can read them. They are
// never written to logs, never returned by any network API and only
// retrievable via the USB serial port (physical access) or shown on the OLED
// during initial setup. See docs/NETWORK_RECOVERY.md.

#include <stddef.h>
#include <stdint.h>

namespace core {

void authBegin();
// Constant time comparison against the stored API token.
bool authCheckToken(const char* token, size_t len);
// Accessors for USB-only commands and the setup display. Do not log.
const char* authApiToken();
const char* authApPassword();
bool authRotateToken();      // new random API token (persisted)
bool authRotateApPassword(); // new random AP password (persisted)

// Access mode (user decision 2026-12-01, docs/dev/DECISIONS.md D11):
//  Open  - normal operation without token from the local network; only
//          critical actions (network changes/reset, restart, access mode)
//          still require the API token.
//  Token - every API call except health/openapi/access requires the token.
//
// Token authentication is switched off as a whole (user decision 2026-12-03,
// docs/dev/DECISIONS.md D24): the device runs in the user's own LAN, so the HTTP
// API never asks for the token and the access mode is fixed to "open". The
// code stays; setting this to true restores the behaviour of D11.
constexpr bool kTokenAuthEnabled = false;
enum class AccessMode : uint8_t { Open = 0, Token = 1 };
AccessMode authAccessMode();
bool authSetAccessMode(AccessMode m);  // persisted
const char* toString(AccessMode m);

// Failed-auth throttling: returns true if the caller is currently locked out.
bool authLockedOut();
void authRecordFailure();
void authRecordSuccess();
uint32_t authFailures();

}  // namespace core
