// Internal helpers shared by the atlas_changes_model*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_changes_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_changes_model {

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

inline std::string trim(std::string_view sv) {
  size_t b = 0;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
  return std::string(sv.substr(b, e - b));
}

inline std::string to_lower(std::string_view sv) {
  std::string out(sv);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

}  // namespace detail_atlas_changes_model

}  // namespace rp::dashboard::atlas_shell
