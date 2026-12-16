// Helpers shared by the atlas_model*.cpp parts. Include only from those files.
#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace rp::dashboard::atlas {

namespace detail_atlas_model {

inline std::string to_lower_ascii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

inline std::string trim_ascii(std::string_view s) {
  std::size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  std::size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

}  // namespace detail_atlas_model

using namespace detail_atlas_model;

}  // namespace rp::dashboard::atlas
