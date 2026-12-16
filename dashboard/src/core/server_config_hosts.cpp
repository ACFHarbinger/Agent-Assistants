// Bind-host classification, validation and the server launch spec.
#include "core/server_config.hpp"

#include <arpa/inet.h>
#include <cctype>
#include <netinet/in.h>

namespace rp::dashboard {

namespace {

std::string lower_copy(const std::string& in) {
  std::string out = in;
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool is_ipv6_literal(const std::string& host) {
  in6_addr a6 {};
  return ::inet_pton(AF_INET6, host.c_str(), &a6) == 1;
}

// 0.0.0.0 or the IPv6 wildcard in any spelling (::, 0:0:0:0:0:0:0:0, [::]).
// Returns 4 or 6 for a wildcard, 0 otherwise.
int wildcard_family(std::string host) {
  if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
    host = host.substr(1, host.size() - 2);
  }
  in_addr a4 {};
  if (::inet_pton(AF_INET, host.c_str(), &a4) == 1) {
    return a4.s_addr == htonl(INADDR_ANY) ? 4 : 0;
  }
  in6_addr a6 {};
  if (::inet_pton(AF_INET6, host.c_str(), &a6) == 1) {
    return IN6_IS_ADDR_UNSPECIFIED(&a6) ? 6 : 0;
  }
  return 0;
}

}  // namespace

bool is_loopback_host(const std::string& host) {
  std::string lower = lower_copy(host);
  if (lower.size() >= 2 && lower.front() == '[' && lower.back() == ']') {
    lower = lower.substr(1, lower.size() - 2);
  }
  return lower == "127.0.0.1" || lower == "localhost" || lower == "::1";
}

bool is_valid_bind_host(const std::string& host) {
  if (host.empty() || host.size() > 253) return false;
  in_addr a4 {};
  if (::inet_pton(AF_INET, host.c_str(), &a4) == 1) return true;
  if (is_ipv6_literal(host)) return true;
  // RFC 1123 hostname: dot-separated labels of 1..63 letters, digits and '-',
  // not starting or ending with '-'. One trailing dot is allowed.
  std::string name = host;
  if (name.back() == '.') name.pop_back();
  if (name.empty()) return false;
  std::size_t start = 0;
  while (start <= name.size()) {
    const std::size_t dot = name.find('.', start);
    const std::size_t end = dot == std::string::npos ? name.size() : dot;
    const std::size_t len = end - start;
    if (len < 1 || len > 63) return false;
    if (name[start] == '-' || name[end - 1] == '-') return false;
    for (std::size_t i = start; i < end; ++i) {
      const unsigned char c = static_cast<unsigned char>(name[i]);
      if (!std::isalnum(c) && c != '-') return false;
    }
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  // An all-numeric dotted name is a malformed IPv4 address, not a hostname.
  return name.find_first_not_of("0123456789.") != std::string::npos;
}

std::string connect_host_for_bind(const std::string& host) {
  switch (wildcard_family(host)) {
    case 4: return "127.0.0.1";
    case 6: return "::1";
    default: return host;
  }
}

std::string url_host(const std::string& host) {
  if (is_ipv6_literal(host)) return "[" + host + "]";
  return host;
}

namespace {

// Which Host names the server answers on a non-loopback bind (control/src/server/security.py):
// loopback names, the bound IP literal and the allowed_hosts entries. A hostname is not served
// by name unless it is listed.
std::string served_hosts_note(const std::string& host, bool wildcard) {
  const std::string list = "allowed_hosts (control/config/default.yaml)";
  if (wildcard) {
    return "Only loopback names and the names and IPs listed in " + list +
           " are served; list there the LAN names other machines use.";
  }
  in_addr a4 {};
  if (::inet_pton(AF_INET, host.c_str(), &a4) == 1 || is_ipv6_literal(host)) {
    return "Only loopback names, " + host + " and the names and IPs listed in " + list +
           " are served; list there the LAN names other machines use.";
  }
  return "Only loopback names, the address " + host + " resolves to and the names and IPs "
         "listed in " + list + " are served; list " + host + " there too, with the LAN names "
         "other machines use.";
}

}  // namespace

std::string non_loopback_warning(const std::string& host) {
  // A malformed host gets the validation error instead, not this warning.
  if (host.empty() || is_loopback_host(host) || !is_valid_bind_host(host)) return {};
  const bool wildcard = wildcard_family(host) != 0;
  return std::string("Not loopback: ") +
         (wildcard ? "the server listens on every network interface"
                   : "the server listens on " + host) +
         ", so other machines can reach it. Bearer tokens travel over plain HTTP "
         "(no TLS yet); use this only on a network you trust. " + served_hosts_note(host, wildcard);
}

std::string server_session_kind_arg(const ServerLaunchOptions& options) {
  // The server reports a non-loopback bind as a network session and refuses a declared
  // loopback kind there, so the form's default "loopback" becomes "network" off loopback.
  if (options.session_kind == "loopback" && !is_loopback_host(options.host)) return "network";
  return options.session_kind;
}

std::string validate_server_launch_options(const ServerLaunchOptions& options) {
  if (!is_valid_bind_host(options.host)) {
    return "Host must be an IPv4 or IPv6 address or a hostname, not '" + options.host + "'";
  }
  if (options.port < 1 || options.port > 65535) {
    return "Port must be in 1..65535, not " + std::to_string(options.port);
  }
  if (options.cpu_job_cap < 1 || options.cpu_job_cap > 64) {
    return "CPU job cap must be in 1..64, not " + std::to_string(options.cpu_job_cap);
  }
  if (options.session_kind != "loopback" && options.session_kind != "ssh-forwarded") {
    return "Session kind must be loopback or ssh-forwarded, not " + options.session_kind;
  }
  return {};
}

ServerLaunchSpec build_server_launch_spec(const std::filesystem::path& repo_root,
                                          const ServerLaunchOptions& options,
                                          const std::string& python_exe) {
  ServerLaunchSpec spec;
  spec.program = python_exe.empty() ? "python3" : python_exe;
  spec.arguments = {
      "-m",
      "src.main",
      "serve",
      "--host",
      options.host,
      "--port",
      std::to_string(options.port),
      "--cpu-job-cap",
      std::to_string(options.cpu_job_cap),
      "--session-kind",
      server_session_kind_arg(options),
  };
  spec.working_directory = repo_root / "control";
  spec.pythonpath = ".";
  spec.host = options.host;
  spec.port = options.port;
  spec.cpu_job_cap = options.cpu_job_cap;
  spec.session_kind = options.session_kind;
  return spec;
}

ServerLaunchSpec build_server_launch_spec(const std::filesystem::path& repo_root,
                                          const std::string& host,
                                          int port,
                                          const std::string& python_exe) {
  ServerLaunchOptions options;
  options.host = host;
  options.port = port;
  return build_server_launch_spec(repo_root, options, python_exe);
}

}  // namespace rp::dashboard
