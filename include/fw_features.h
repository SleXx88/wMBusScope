// Features left out of firmware builds with too little flash for them.
//
// Rule (user decision 2026-12-10): boards with little memory stay supported;
// a feature that does not fit is left out on that board only, shown under
// "Funktionen dieser Firmware" (GET /capabilities) and in the README table
// "Was geht auf welchem Board". Kept out of platformio.ini on purpose: an edit
// there deletes the build folders of all boards.
#pragma once
#include <sdkconfig.h>

// TLS (e-mail over SSL/STARTTLS, online update fetched by the device itself):
// mbedTLS client and 55 KB CA bundle. Left out of the self-built ESP32 firmware:
// its app slot (partitions/wmbusscope_custom_4MB.csv, 1.81 MB) cannot grow by an
// update, and without PSRAM a classic ESP32 rarely has the RAM for a handshake.
// The browser then fetches updates, e-mail goes unencrypted to a server in the LAN.
#if defined(MS_BOARD_CUSTOM) && defined(CONFIG_IDF_TARGET_ESP32)
#define MS_FEATURE_TLS 0
#else
#define MS_FEATURE_TLS 1
#endif
