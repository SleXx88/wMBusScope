#include "captive_dns.h"

#include <fcntl.h>
#include <lwip/sockets.h>
#include <stdlib.h>
#include <unistd.h>

#include "netutil.h"

namespace net {
namespace {
constexpr size_t kOut = netutil::kDnsMaxQuery + 16;
int g_sock = -1;
uint8_t* g_buf = nullptr;  // query, then answer; only while the setup WLAN is on
uint32_t g_ip = 0;         // host order
}  // namespace

void captiveDnsStop() {
  if (g_sock >= 0) close(g_sock);
  g_sock = -1;
  free(g_buf);
  g_buf = nullptr;
}

bool captiveDnsStart(uint32_t ip) {
  captiveDnsStop();
  g_ip = ntohl(ip);
  g_buf = static_cast<uint8_t*>(malloc(netutil::kDnsMaxQuery + kOut));
  g_sock = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(53);
  a.sin_addr.s_addr = ip;
  if (g_buf && g_sock >= 0 && bind(g_sock, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0 &&
      fcntl(g_sock, F_SETFL, O_NONBLOCK) == 0)
    return true;
  captiveDnsStop();
  return false;
}

void captiveDnsPoll() {
  if (g_sock < 0) return;
  for (int i = 0; i < 8; ++i) {
    sockaddr_in from = {};
    socklen_t fl = sizeof(from);
    const int n = recvfrom(g_sock, g_buf, netutil::kDnsMaxQuery, 0, reinterpret_cast<sockaddr*>(&from), &fl);
    if (n <= 0) return;
    uint8_t* out = g_buf + netutil::kDnsMaxQuery;
    const size_t k = netutil::dnsCaptiveReply(g_buf, static_cast<size_t>(n), g_ip, out, kOut);
    if (k) sendto(g_sock, out, k, 0, reinterpret_cast<sockaddr*>(&from), fl);
  }
}

}  // namespace net
