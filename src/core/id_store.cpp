#include "id_store.h"

#include <Preferences.h>
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <string.h>

#include <memory>
#include <new>

#include "api/serial_api.h"
#include "lazy_mutex.h"
#include "wmbus_crypto.cpp"

namespace core {
namespace {

constexpr const char* kLabel = "spiffs";  // partition of the second area
constexpr size_t kAreaBytes = 0x8000;
constexpr size_t kPageEntries = 126;      // one page is always kept free by NVS
// Entries that stay free in the first area for settings: rewriting a block
// needs room for the old and the new copy, and mail, MQTT and network settings
// may still be added.
constexpr size_t kReserve = 130;

SemaphoreHandle_t g_mux = nullptr;
enum class Ext : uint8_t { Unknown, Absent, Ready, Failed } g_ext = Ext::Unknown;
esp_partition_t g_part;  // must outlive the NVS area

struct Lock {
  Lock() { xSemaphoreTake(lazyMutex(g_mux), portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_mux); }
};

// The marker in the first area says that the second one is ours. Without it
// (new device, or the settings were erased over USB) the content is leftover.
bool marked() {
  Preferences p;
  if (!p.begin("ms_ext", true)) return false;
  const bool m = p.getUChar("v", 0) == 1;
  p.end();
  return m;
}

// Under g_mux. create = false: only open an area that exists.
bool ext(bool create) {
  if (g_ext == Ext::Ready) return true;
  if (g_ext == Ext::Failed) return false;
  const bool known = g_ext == Ext::Unknown && marked();
  if (!known && !create) {
    g_ext = Ext::Absent;
    return false;
  }
  g_ext = Ext::Failed;
  const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, kLabel);
  if (!p || p->size < kAreaBytes) return false;
  g_part = *p;
  g_part.size = kAreaBytes;
  if (!known && esp_partition_erase_range(&g_part, 0, kAreaBytes) != ESP_OK) return false;
  const esp_err_t e = nvs_flash_init_partition_ptr(&g_part);
  if (e != ESP_OK) {  // never erased here: that would lose records without asking
    api::serialLog("error", "second settings area not usable: %s", esp_err_to_name(e));
    return false;
  }
  if (!known) {
    Preferences m;
    const bool ok = m.begin("ms_ext", false) && m.putUChar("v", 1) == 1;
    m.end();
    if (!ok) return false;
    api::serialLog("info", "second settings area created");
  }
  g_ext = Ext::Ready;
  return true;
}

bool open(Preferences& p, const char* ns, bool read_only, bool second) {
  return second ? p.begin(ns, read_only, kLabel) : p.begin(ns, read_only);
}

bool has(const char* ns, const char* id, bool second) {
  if (second && !ext(false)) return false;
  Preferences p;
  if (!open(p, ns, true, second)) return false;
  const bool r = p.isKey(id);
  p.end();
  return r;
}

size_t read(const char* ns, const char* id, void* buf, size_t cap, bool str) {
  Lock l;
  for (const bool second : {false, true}) {
    if (!has(ns, id, second)) continue;
    Preferences p;
    if (!open(p, ns, true, second)) continue;
    size_t n = 0;
    if (str) {
      static_cast<char*>(buf)[0] = 0;
      n = p.getString(id, static_cast<char*>(buf), cap);
      if (n) n = strlen(static_cast<char*>(buf));
    } else {
      n = p.getBytes(id, buf, cap);
    }
    p.end();
    return n;
  }
  return 0;
}

bool writeTo(const char* ns, const char* id, const void* data, size_t len, bool str, bool second) {
  Preferences p;
  if (!open(p, ns, false, second)) return false;
  const bool ok = str ? p.putString(id, static_cast<const char*>(data)) == len : p.putBytes(id, data, len) == len;
  p.end();
  return ok;
}

void removeFrom(const char* ns, const char* id, bool second) {
  if (!has(ns, id, second)) return;
  Preferences p;
  if (!open(p, ns, false, second)) return;
  p.remove(id);
  p.end();
}

bool roomInFirst(size_t len) {
  nvs_stats_t s;
  if (nvs_get_stats(nullptr, &s) != ESP_OK) return true;
  return s.free_entries >= kPageEntries + kReserve + len / 32 + 4;
}

bool write(const char* ns, const char* id, const void* data, size_t len, bool str) {
  Lock l;
  const bool in_first = has(ns, id, false), in_second = !in_first && has(ns, id, true);
  bool second = in_second || (!in_first && !roomInFirst(len));
  if (second && !ext(true)) second = false;
  bool ok = writeTo(ns, id, data, len, str, second);
  if (!ok && !second && ext(true)) {  // first area full: the record moves
    second = true;
    ok = writeTo(ns, id, data, len, str, true);
  }
  // Reading prefers the first area, an old copy there must go.
  if (ok && second) removeFrom(ns, id, false);
  return ok;
}

// Copies one record to the second area, then removes it from the first. Reading
// finds it at any point in between. Under g_mux.
bool move(const char* ns, const char* id, bool str, char* buf, size_t cap) {
  Preferences p;
  if (!p.begin(ns, true)) return false;
  buf[0] = 0;
  size_t n = str ? p.getString(id, buf, cap) : p.getBytes(id, buf, cap);
  p.end();
  if (str) n = strlen(buf);
  if (!n || !writeTo(ns, id, buf, n, str, true)) return false;
  removeFrom(ns, id, false);
  return true;
}

}  // namespace

void idStoreMakeRoom() {
  Lock l;
  if (roomInFirst(0)) return;
  struct Rec {
    char id[9];
    bool str;
  };
  constexpr size_t kMax = 24, kBuf = 1024;
  std::unique_ptr<Rec[]> rec(new (std::nothrow) Rec[kMax]);
  std::unique_ptr<char[]> buf(new (std::nothrow) char[kBuf]);
  if (!rec || !buf || !ext(true)) return;
  unsigned moved = 0;
  for (const char* ns : {"ms_point", "ms_cost", "ms_keys"}) {
    size_t n = 0;  // collected first: the iterator must not see changes
    nvs_iterator_t it = nvs_entry_find(NVS_DEFAULT_PART_NAME, ns, NVS_TYPE_ANY);
    for (; it && n < kMax; it = nvs_entry_next(it)) {
      nvs_entry_info_t e;
      nvs_entry_info(it, &e);
      if (strlen(e.key) != 8 || (e.type != NVS_TYPE_STR && e.type != NVS_TYPE_BLOB)) continue;  // not "_g"
      strlcpy(rec[n].id, e.key, sizeof(rec[n].id));
      rec[n++].str = e.type == NVS_TYPE_STR;
    }
    if (it) nvs_release_iterator(it);
    for (size_t i = 0; i < n && !roomInFirst(0); ++i) moved += move(ns, rec[i].id, rec[i].str, buf.get(), kBuf);
  }
  wmbus::secureZero(buf.get(), kBuf);  // held AES keys
  api::serialLog("info", "settings: %u records moved to the second area", moved);
}

size_t idStoreGet(const char* ns, const char* id, void* buf, size_t cap) { return read(ns, id, buf, cap, false); }
size_t idStoreGetString(const char* ns, const char* id, char* buf, size_t cap) { return read(ns, id, buf, cap, true); }
bool idStorePut(const char* ns, const char* id, const void* data, size_t len) {
  return write(ns, id, data, len, false);
}
bool idStorePutString(const char* ns, const char* id, const char* s) { return write(ns, id, s, strlen(s), true); }
void idStoreRemove(const char* ns, const char* id) {
  Lock l;
  removeFrom(ns, id, false);
  removeFrom(ns, id, true);
}

}  // namespace core
