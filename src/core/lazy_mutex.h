#pragma once
// Mutex that is created on first use, safely from any task.
//
// The serial command task starts before net/mqtt/mail/storage::begin() run,
// and in safe mode those begin() calls are skipped entirely. A command that
// reached a module before its begin() used to take a NULL mutex and abort
// (assert in xQueueSemaphoreTake). With lazyMutex() every Lock creates the
// mutex itself if needed; begin() uses the same call, so two tasks racing on
// first use end up with one and the same mutex.

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace core {

inline SemaphoreHandle_t lazyMutex(SemaphoreHandle_t& h) {
  SemaphoreHandle_t m = __atomic_load_n(&h, __ATOMIC_ACQUIRE);
  if (m != nullptr) return m;
  SemaphoreHandle_t fresh = xSemaphoreCreateMutex();
  configASSERT(fresh != nullptr);
  SemaphoreHandle_t expected = nullptr;
  if (__atomic_compare_exchange_n(&h, &expected, fresh, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return fresh;
  vSemaphoreDelete(fresh);  // another task was first: use its mutex
  return expected;
}

}  // namespace core
