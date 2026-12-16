// Helpers shared by the ca_orchestrate_core*.cpp files.
#pragma once

#include "screens/ca_orchestrate/ca_orchestrate_core.hpp"

#include <algorithm>
#include <cctype>

namespace rp::dashboard::ca_orchestrate {

namespace detail_ca_orchestrate_core {

inline bool is_blank(const std::string& text) {
  return std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c) != 0; });
}

inline std::string trimmed(const std::string& text) {
  size_t a = 0, b = text.size();
  while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
  return text.substr(a, b - a);
}

}  // namespace detail_ca_orchestrate_core

}  // namespace rp::dashboard::ca_orchestrate
