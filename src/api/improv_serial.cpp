#include "improv_serial.h"
#include "fw_version.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "app_context.h"
#include "improv.h"
#include "network/net_manager.h"
#include "serial_api.h"

namespace api {
namespace {

#if CONFIG_IDF_TARGET_ESP32S3
constexpr char kChip[] = "ESP32-S3";
#else
constexpr char kChip[] = "ESP32";
#endif

enum class Job : uint8_t { None, Connect, Connecting, Scan, Scanning };
Job g_job = Job::None;
improv::Request g_req;  // holds the WLAN password only until it is handed over
uint32_t g_scan_id = 0;

void sendByte(improv::Type t, uint8_t v) {
  uint8_t b[improv::kHeader + 2];
  serialWriteRaw(b, improv::buildByte(b, sizeof(b), t, v));
}
void sendState(improv::State s) { sendByte(improv::Type::CurrentState, static_cast<uint8_t>(s)); }
void sendError(improv::Error e) { sendByte(improv::Type::ErrorState, static_cast<uint8_t>(e)); }

void sendResult(improv::Command c, const char* const* strings, size_t count) {
  static uint8_t b[improv::kMaxPacket];  // serial task only
  serialWriteRaw(b, improv::buildResult(b, sizeof(b), static_cast<uint8_t>(c), strings, count));
}

void sendUrl(improv::Command c) {
  char url[32];
  snprintf(url, sizeof(url), "http://%s/", WiFi.localIP().toString().c_str());
  const char* s[] = {url};
  sendResult(c, s, 1);
}

void clearRequest() {
  volatile char* p = g_req.pass;
  for (size_t i = 0; i < sizeof(g_req.pass); ++i) p[i] = 0;
}

void startConnect() {
  JsonDocument d;
  JsonObject s = d["sta"].to<JsonObject>();
  s["enabled"] = true;
  s["ssid"] = g_req.ssid;
  s["dhcp"] = true;
  if (g_req.pass[0]) s["password"] = static_cast<const char*>(g_req.pass);
  else s["password_clear"] = true;
  const net::Result r = net::applyCandidate(d.as<JsonObjectConst>(), true);
  if (r.code) {
    serialLog("warn", "improv: %s", r.message);  // names the field, never its value
    sendError(improv::Error::UnableToConnect);
    sendState(net::staConnected() ? improv::State::Provisioned : improv::State::Ready);
    g_job = Job::None;
  } else {
    g_job = Job::Connecting;
  }
}

void finishScan() {
  JsonDocument d;
  if (!net::fillScanJob(g_scan_id, d.to<JsonObject>())) {
    g_job = Job::None;
    return;
  }
  if (d["state"] == "running") return;
  g_job = Job::None;
  JsonArrayConst list = d["result"];
  for (size_t i = 0; i < list.size(); ++i) {
    const char* ssid = list[i]["ssid"] | "";
    bool show = ssid[0] != 0;  // strongest first: list every name once, no hidden ones
    for (size_t k = 0; k < i && show; ++k) show = strcmp(ssid, list[k]["ssid"] | "") != 0;
    if (!show) continue;
    char rssi[8];
    snprintf(rssi, sizeof(rssi), "%d", list[i]["rssi_dbm"] | 0);
    const char* s[] = {ssid, rssi, list[i]["encryption"] == "open" ? "NO" : "YES"};
    sendResult(improv::Command::ScanNetworks, s, 3);
  }
  sendResult(improv::Command::ScanNetworks, nullptr, 0);  // end of the list
}

}  // namespace

void improvHandle(const uint8_t* packet, size_t n) {
  improv::Request r;
  if (!improv::parse(packet, n, r)) return;
  if (r.error != improv::Error::None) {
    sendError(r.error);
    return;
  }
  switch (static_cast<improv::Command>(r.command)) {
    case improv::Command::RequestState:
      if (g_job == Job::Connect || g_job == Job::Connecting) {
        sendState(improv::State::Provisioning);
      } else if (net::staConnected()) {
        sendState(improv::State::Provisioned);
        sendUrl(improv::Command::RequestState);
      } else {
        sendState(improv::State::Ready);
      }
      break;
    case improv::Command::DeviceInfo: {
      char name[33];
      net::hostname(name, sizeof(name));
      // The first entry has to match "name" in the installer manifest: then the
      // installer offers an update that keeps the settings.
      const char* s[] = {"wMBusScope", MS_FW_VERSION, kChip, name};
      sendResult(improv::Command::DeviceInfo, s, 4);
      break;
    }
    case improv::Command::WifiSettings:
    case improv::Command::ScanNetworks: {
      const bool wifi = static_cast<improv::Command>(r.command) == improv::Command::WifiSettings;
      if (app::ctx().safe_mode || g_job != Job::None) {
        sendError(improv::Error::Unknown);
        break;
      }
      if (wifi) {
        sendError(improv::Error::None);
        sendState(improv::State::Provisioning);
        g_req = r;
      }
      g_job = wifi ? Job::Connect : Job::Scan;  // started in improvPoll(), the network may still be booting
      break;
    }
    default: break;
  }
  volatile char* p = r.pass;
  for (size_t i = 0; i < sizeof(r.pass); ++i) p[i] = 0;
}

void improvPoll() {
  switch (g_job) {
    case Job::None: return;
    case Job::Connect:
      if (!net::ready()) return;
      startConnect();
      clearRequest();
      return;
    case Job::Connecting: {
      const net::ChangeState s = net::changeState();
      if (s == net::ChangeState::Running) return;
      g_job = Job::None;
      if (s == net::ChangeState::Connected) {
        sendState(improv::State::Provisioned);
        sendUrl(improv::Command::WifiSettings);
      } else {
        sendError(improv::Error::UnableToConnect);
        sendState(improv::State::Ready);
      }
      return;
    }
    case Job::Scan:
      if (!net::ready()) return;
      g_scan_id = net::startScan();
      if (g_scan_id) g_job = Job::Scanning;  // else: a scan for the web page runs, wait for its end
      return;
    case Job::Scanning: finishScan(); return;
  }
}

}  // namespace api
