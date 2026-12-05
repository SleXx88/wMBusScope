#pragma once
// The firmware links with -Wl,--wrap=esp_partition_* (flash wear counters in
// src/core/flash_wear.cpp). Tests do not build src/, so they pass the calls
// straight through. Include once per test program.
#ifdef ARDUINO
#include <esp_partition.h>

extern "C" {
esp_err_t __real_esp_partition_erase_range(const esp_partition_t* p, size_t off, size_t size);
esp_err_t __real_esp_partition_write(const esp_partition_t* p, size_t off, const void* src, size_t size);
esp_err_t __real_esp_partition_write_raw(const esp_partition_t* p, size_t off, const void* src, size_t size);
esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t* p, size_t off, size_t size) {
  return __real_esp_partition_erase_range(p, off, size);
}
esp_err_t __wrap_esp_partition_write(const esp_partition_t* p, size_t off, const void* src, size_t size) {
  return __real_esp_partition_write(p, off, src, size);
}
esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t* p, size_t off, const void* src, size_t size) {
  return __real_esp_partition_write_raw(p, off, src, size);
}
}
#endif
