#pragma once
// Stored records per meter (tariff, AES key, measuring point), key = meter id.
//
// The NVS partition has 20 KB and also holds WLAN, MQTT, mail and everything
// else. About twelve meters with key and tariff fill it up (measured
// 14.12.2026, D72), after that not even the WLAN settings could be saved. New
// records therefore go to a second NVS area once the first one runs low: the
// first 32 KB of the data partition "spiffs", which every partition table of
// this project has and nothing else uses. Existing records stay where they
// are, so an older firmware (rollback after an update) still finds them.
//
// The second area is only set up when it is needed for the first time.

#include <stddef.h>

namespace core {

// Copies the record into buf and returns its length; 0 = none (or too long).
size_t idStoreGet(const char* ns, const char* id, void* buf, size_t cap);
// String records (written by putString): buf is terminated, length without NUL.
size_t idStoreGetString(const char* ns, const char* id, char* buf, size_t cap);
bool idStorePut(const char* ns, const char* id, const void* data, size_t len);
bool idStorePutString(const char* ns, const char* id, const char* s);
void idStoreRemove(const char* ns, const char* id);
// Before a meter is added: moves records to the second area until the first one
// has its reserve again (it may have filled up with an older firmware).
void idStoreMakeRoom();

}  // namespace core
