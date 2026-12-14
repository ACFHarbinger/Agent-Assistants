#include "support/no_live_control.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <string>

namespace {

// The ports a real install listens on: control (8878, and Rogue Play's 8877), the remote
// listener (5555) and A2A (18931).
bool is_live_port(const std::string& text) {
  const int port = std::atoi(text.c_str());
  for (int live : {8877, 8878, 5555, 18931}) {
    if (port == live) return true;
  }
  return false;
}

[[noreturn]] void refuse(const std::string& why) {
  std::fprintf(stderr, "no_live_control: refusing to run: %s does not name a throwaway server\n",
               why.c_str());
  std::_Exit(2);
}

void refuse_live_arguments() {
  for (const char* name : {"RP_REVIEW_LIVE_PORT", "RP_TASKS_LIVE_PORT", "RP_OVERVIEW_LIVE_PORT",
                           "RP_JOBS_LIVE_PORT", "RP_LIBRARY_LIVE_PORT", "RP_CURATE_LIVE_PORT",
                           "RP_TRAINING_LIVE_PORT", "RP_DRAFTS_LIVE_PORT", "RP_PRESETS_LIVE_PORT",
                           "RP_PROVENANCE_LIVE_PORT", "RP_SEARCH_LIVE_PORT"}) {
    const char* value = std::getenv(name);
    if (value != nullptr && is_live_port(value)) refuse(name);
  }
  // The hand-run programs take their server as `--port N` or `--url http://host:N`.
  std::ifstream command_line("/proc/self/cmdline", std::ios::binary);
  std::string option;
  for (std::string argument; std::getline(command_line, argument, '\0'); option = argument) {
    if ((option == "--port" && is_live_port(argument)) ||
        (option == "--url" && is_live_port(argument.substr(argument.rfind(':') + 1)))) {
      refuse(option + " " + argument);
    }
  }
}

// Bound and never listening: connections are refused, and nothing else can take the port
// while this process lives. The socket is deliberately never closed.
int bind_closed_port() {
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t size = sizeof address;
  if (fd < 0 || ::bind(fd, reinterpret_cast<const sockaddr*>(&address), size) != 0 ||
      ::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
    std::perror("no_live_control: cannot reserve a closed port");
    std::_Exit(2);  // never fall through to the default control URL
  }
  return ntohs(address.sin_port);
}

int install() {
  refuse_live_arguments();
  const int port = bind_closed_port();
  std::string url = "http://127.0.0.1:" + std::to_string(port);
  // The server a test's runner started for it. Only a loopback one on a spare port.
  if (const char* named = std::getenv("CA_TEST_CONTROL_URL")) {
    url = named;
    if (url.rfind("http://127.0.0.1:", 0) != 0 || is_live_port(url.substr(url.rfind(':') + 1))) {
      refuse("CA_TEST_CONTROL_URL " + url);
    }
  }
  if (::setenv("CA_CONTROL_URL", url.c_str(), 1) != 0 || ::unsetenv("ROGUE_PLAY_CONTROL_URL") != 0) {
    std::perror("no_live_control: cannot set the control URL");
    std::_Exit(2);
  }
  return port;
}

const int g_port = install();

}  // namespace

int rp::dashboard::test::closed_control_port() { return g_port; }
