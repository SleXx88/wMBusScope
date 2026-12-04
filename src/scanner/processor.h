#pragma once
// Processor task: raw radio frames -> 3-of-6 decode -> CRC -> header ->
// whitelist filter -> telegram ring buffer + per-meter statistics.
// Frames of foreign meters are discarded right after the header check; only
// anonymous counters remain (see Counters::foreign_*).

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "telegram_store.h"
#include "wmbus_crypto.h"

namespace scanner {

// Re-create the CRC-stripped, decrypted (own key, if stored) data of a
// telegram from the ring for consumers outside the processor task (API, SD).
// `h` is re-parsed from the data. Returns false if the frame is not CRC-valid.
bool restoreTelegram(const TelegramRecord& r, uint8_t* data, size_t cap, size_t& len, wmbus::Header& h,
                     wmbus::Security& sec);

QueueHandle_t createRxQueue();  // bounded queue radio -> processor
bool startProcessorTask(QueueHandle_t in);
uint32_t processorTaskStackFree();

}  // namespace scanner
