// The guard itself (support/no_live_control.hpp): a client that resolves its server from the
// environment gets a closed port of this process's own, or the server a runner named in
// CA_TEST_CONTROL_URL, never the default control URL.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <iostream>

#include "core/url_policy.hpp"
#include "support/no_live_control.hpp"

int main() {
  const int port = rp::dashboard::test::closed_control_port();
  const auto resolved = rp::dashboard::resolve_control_url();

  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(static_cast<uint16_t>(port));
  const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  const bool refused =
      ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 &&
      errno == ECONNREFUSED;
  ::close(fd);

  const char* named = std::getenv("CA_TEST_CONTROL_URL");
  const bool aimed = named ? resolved.url.origin == named : resolved.url.port == port;
  const bool ok = resolved.ok && aimed && resolved.url.port != rp::dashboard::kDefaultControlPort &&
                  port != rp::dashboard::kDefaultControlPort && refused &&
                  std::getenv("ROGUE_PLAY_CONTROL_URL") == nullptr;
  std::cout << "no_live_control_test: " << (ok ? "PASS" : "FAIL") << " (resolved "
            << resolved.url.origin << ", closed port " << port << ", refused " << refused << ")\n";
  return ok ? 0 : 1;
}
