#pragma once
// Web interface compiled into the firmware (D58, tools/pio_web_embed.py):
// gzip-compressed files in flash, served without a file system.

#include <stddef.h>
#include <stdint.h>

namespace api {

struct WebAsset {
  const char* path;  // served path, e.g. "/index.html", "/a/app.<hash>.js"
  const char* type;  // content type
  const uint8_t* gz;  // gzip data in flash
  uint32_t len;
};

// nullptr if unknown. "/" is index.html.
const WebAsset* findWebAsset(const char* path);
// Short hash over all files (ETag of index.html, shown in /system).
const char* webAssetsHash();
size_t webAssetsCount();
size_t webAssetsBytes();

}  // namespace api
