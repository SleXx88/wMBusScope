#include "serial_api.h"

#include <stdarg.h>

#include "app_context.h"
#include "commands.h"
#include "improv.h"
#include "improv_serial.h"
#include "core/log_ring.h"
#include "core/system_info.h"
#include "scanner/telegram_store.h"

namespace api {

static SemaphoreHandle_t g_tx_mutex = nullptr;
static volatile uint32_t g_dropped = 0;
static constexpr size_t kMaxLine = 512;

// Collects output and writes it to Serial in blocks (ArduinoJson writes byte
// by byte). Used only under g_tx_mutex (one static buffer).
//
// Native USB (USB-Serial/JTAG) on Arduino-ESP32 2.0.17 (HWCDC.cpp, read
// 2026-12-03 after byte loss on the ESP32-S3):
//  - the interrupt copies up to 64 bytes from the TX ring into the endpoint
//    FIFO and ignores how many bytes the FIFO accepted;
//  - HWCDC::flush() discards the whole ring whenever the driver's
//    "connected" flag is false (it is false until the first IN_EMPTY after
//    an idle period), which cut off the start of response lines.
// So: never call Serial.flush(); hand over one FIFO's worth at a time and wait
// (bounded) until both the ring and the endpoint FIFO are free again before
// the next chunk (ring empty alone still lost parts of every ~20th line).
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
#include "hal/usb_serial_jtag_ll.h"
constexpr size_t kSerialChunk = 64;
constexpr bool kSerialPaced = true;
#else
constexpr size_t kSerialChunk = 256;
constexpr bool kSerialPaced = false;
#endif
// Self-built ESP32-S3 boards have native USB, a USB-UART bridge on UART0, or
// both: listen on both ports and answer where the last request came from. Until
// the first request the (log) output goes to both.
#if defined(MS_BOARD_CUSTOM) && ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
#define MS_DUAL_SERIAL 1
enum class Port : uint8_t { Both, Usb, Uart };
static volatile Port g_port = Port::Both;
#else
#define MS_DUAL_SERIAL 0
#endif
static int g_tx_ring_free = 0;  // free TX ring space when empty (after begin)

static void waitTxRingEmpty() {
  if (!kSerialPaced || g_tx_ring_free <= 0) return;
  // At most ~30 ms per chunk. Without a USB host (no SOF) do not wait at all;
  // HWCDC then keeps only the newest bytes in its ring.
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  if (!HWCDC::isPlugged()) return;
#endif
  for (int i = 0; i < 30; ++i) {
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
    if (Serial.availableForWrite() >= g_tx_ring_free && usb_serial_jtag_ll_txfifo_writable()) return;
#endif
    vTaskDelay(1);
  }
}

class ChunkedSerial : public Print {
 public:
  size_t write(uint8_t c) override {
    buf_[n_++] = c;
    if (n_ == kSerialChunk) flushChunk();
    return 1;
  }
  size_t write(const uint8_t* b, size_t len) override {
    for (size_t i = 0; i < len; ++i) write(b[i]);
    return len;
  }
  void flushChunk() {
    if (n_) {
#if MS_DUAL_SERIAL
      if (g_port != Port::Usb) Serial0.write(buf_, n_);
      if (g_port != Port::Uart)
#endif
      {
        waitTxRingEmpty();
        Serial.write(buf_, n_);
      }
    }
    n_ = 0;
  }

 private:
  static uint8_t buf_[kSerialChunk];
  size_t n_ = 0;
};
uint8_t ChunkedSerial::buf_[kSerialChunk];

void serialBegin() {
  Serial.setRxBufferSize(1024);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  // Native USB (USB-Serial/JTAG): a full response line must fit the TX ring
  // (default 256 B dropped bytes mid-line with a zero timeout). HWCDC stops
  // waiting by itself when no host is attached (SOF detection); with a host
  // that does not read, a write waits at most 20 ms. The radio task never writes.
  Serial.setTxBufferSize(4096);
  Serial.setTxTimeoutMs(20);
#endif
  Serial.begin(115200);
#if MS_DUAL_SERIAL
  Serial0.setRxBufferSize(1024);
  Serial0.setTxBufferSize(2048);
  Serial0.begin(115200);
#endif
  g_tx_ring_free = Serial.availableForWrite();
  g_tx_mutex = xSemaphoreCreateMutex();
}

uint32_t serialDroppedLines() { return g_dropped; }

bool serialEmit(const JsonDocument& doc) {
  if (g_tx_mutex == nullptr || xSemaphoreTake(g_tx_mutex, pdMS_TO_TICKS(20)) != pdTRUE) {
    g_dropped++;
    return false;
  }
  ChunkedSerial out;
  const size_t len = serializeJson(doc, out);
  // USB-Serial/JTAG sends no zero-length packet: a line whose length is a
  // multiple of the 64-byte packet size stayed in the host driver until the
  // next output arrived (2026-12-03: {"job_id":NN} responses with a 12-char
  // request id were exactly 64 bytes and timed out). "\r" is ignored by readers.
  if (kSerialPaced && (len + 1) % 64 == 0) out.write('\r');
  out.write('\n');
  out.flushChunk();
  xSemaphoreGive(g_tx_mutex);
  return true;
}

bool serialWriteRaw(const uint8_t* data, size_t n) {
  if (n == 0 || g_tx_mutex == nullptr || xSemaphoreTake(g_tx_mutex, pdMS_TO_TICKS(200)) != pdTRUE) {
    g_dropped++;
    return false;
  }
  ChunkedSerial out;
  out.write(data, n);
  if (kSerialPaced && (n + 1) % 64 == 0) out.write('\n');  // see serialEmit()
  out.write('\n');
  out.flushChunk();
  xSemaphoreGive(g_tx_mutex);
  return true;
}

void serialLog(const char* level, const char* fmt, ...) {
  char msg[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  core::logRingAdd(level, msg);
  JsonDocument d;
  d["t"] = "log";
  d["lvl"] = level;
  d["ts_ms"] = static_cast<uint64_t>(esp_timer_get_time() / 1000);
  d["msg"] = msg;
  serialEmit(d);
}

static void sendError(const char* id, const char* code, const char* message) {
  JsonDocument r;
  r["t"] = "resp";
  if (id) r["id"] = id; else r["id"] = nullptr;
  r["ok"] = false;
  r["error"]["code"] = code;
  r["error"]["message"] = message;
  serialEmit(r);
}

static void handleLine(const char* line, size_t len) {
  JsonDocument req;
  DeserializationError err = deserializeJson(req, line, len);
  if (err) {
    sendError(nullptr, "bad_json", err.c_str());
    return;
  }
  const char* id = req["id"] | "";
  const char* cmd = req["cmd"] | "";
  if (strlen(id) > 40) {
    sendError(nullptr, "bad_request", "id too long");
    return;
  }
  JsonDocument r;
  r["t"] = "resp";
  r["id"] = id;
  JsonObject data = r["data"].to<JsonObject>();
  CmdError e;
  {
    Guard g;
    e = dispatch(cmd, req["args"].as<JsonObjectConst>(), data, Transport::Serial);
  }
  if (e.code) {
    sendError(id, e.code, e.message);
    return;
  }
  r["ok"] = true;
  serialEmit(r);
}

// Push own telegrams as events while streaming is enabled. Runs in the serial
// task; never touches the radio path. Missed records are reported as a gap.
static void streamTelegrams() {
  static uint32_t last_seq = 0;
  static bool was_enabled = false;
  if (!streamEnabled()) {
    was_enabled = false;
    return;
  }
  uint32_t oldest, newest;
  scanner::storeRange(oldest, newest);
  if (!was_enabled) {  // start streaming from "now"
    last_seq = newest;
    was_enabled = true;
    return;
  }
  if (newest <= last_seq) return;
  if (oldest > last_seq + 1) {
    JsonDocument g;
    g["t"] = "evt";
    g["type"] = "gap";
    g["boot_id"] = core::bootId();
    g["data"]["missed_from_seq"] = last_seq + 1;
    g["data"]["missed_to_seq"] = oldest - 1;
    serialEmit(g);
    last_seq = oldest - 1;
  }
  static scanner::TelegramRecord rec;
  while (last_seq < newest && scanner::storeQuery(last_seq, -1, &rec, 1) == 1) {
    JsonDocument ev;
    ev["t"] = "evt";
    ev["type"] = "telegram";
    ev["boot_id"] = core::bootId();
    {
      Guard g;
      fillTelegram(ev["data"].to<JsonObject>(), rec);
    }
    if (!serialEmit(ev)) break;  // retry next round
    last_seq = rec.seq;
  }
}

struct LineReader {
  char buf[kMaxLine + 1];
  size_t n = 0;
  bool overflow = false;
  uint32_t last_ms = 0;

  template <typename OnLine>
  void poll(Stream& in, OnLine on_line) {
    const uint8_t* ub = reinterpret_cast<const uint8_t*>(buf);
    // An incomplete packet (cable pulled) must not swallow the next request.
    if (n && !overflow && improv::isPacket(ub, n) && millis() - last_ms > 1000) n = 0;
    while (in.available() > 0) {
      const int c = in.read();
      if (c < 0) break;
      last_ms = millis();
      if (!overflow && improv::isPacket(ub, n)) {  // binary: may contain line ends
        buf[n++] = static_cast<char>(c);
        if (improv::packetLength(ub, n) == n) {
          on_line();
          improvHandle(ub, n);
          memset(buf, 0, n);  // may have held a WLAN password
          n = 0;
        }
        continue;
      }
      if (c == '\r') continue;
      if (c == '\n') {
        if (overflow || n > 0) on_line();
        if (overflow) {
          sendError(nullptr, "line_too_long", "max 512 bytes");
        } else if (n > 0) {
          buf[n] = 0;
          handleLine(buf, n);
        }
        n = 0;
        overflow = false;
        continue;
      }
      if (n < kMaxLine) buf[n++] = static_cast<char>(c);
      else overflow = true;
    }
  }
};

static void serialTask(void*) {
  static LineReader usb;
#if MS_DUAL_SERIAL
  static LineReader uart;
#endif
  for (;;) {
#if MS_DUAL_SERIAL
    usb.poll(Serial, [] { g_port = Port::Usb; });
    // A floating RX pin can produce noise: only a line that looks like a
    // request moves the output to the UART.
    uart.poll(Serial0, [] { if (uart.n > 0 && (uart.buf[0] == '{' || uart.buf[0] == 'I')) g_port = Port::Uart; });
#else
    usb.poll(Serial, [] {});
#endif
    improvPoll();
    streamTelegrams();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void startSerialTask() {
  // Low priority, pinned to the protocol core (core 0 hosts WiFi; the command
  // task is not time critical). Stack sized for ArduinoJson documents.
  xTaskCreatePinnedToCore(serialTask, "serial_api", 5120, nullptr, 2, nullptr, 0);
}

}  // namespace api
