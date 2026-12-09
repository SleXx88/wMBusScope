#include "web_assets.h"

#include <string.h>

namespace api {

#include "web_assets_data.h"  // generated: kWebAssets, kWebAssetsHash

const WebAsset* findWebAsset(const char* path) {
  if (!path || !*path) return nullptr;
  if (!strcmp(path, "/")) path = "/index.html";
  for (const WebAsset& a : kWebAssets)
    if (!strcmp(a.path, path)) return &a;
  return nullptr;
}

const char* webAssetsHash() { return kWebAssetsHash; }

size_t webAssetsCount() { return sizeof(kWebAssets) / sizeof(kWebAssets[0]); }

size_t webAssetsBytes() {
  size_t n = 0;
  for (const WebAsset& a : kWebAssets) n += a.len;
  return n;
}

}  // namespace api
