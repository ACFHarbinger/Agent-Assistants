// Internal helpers shared by the atlas_index_model*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_index_model.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <variant>

#include "core/url_policy.hpp"
#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_index_model {

inline std::string to_lower(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

inline std::string trim(std::string_view sv) {
  size_t b = 0;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
  return std::string(sv.substr(b, e - b));
}

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

}  // namespace detail_atlas_index_model

}  // namespace rp::dashboard::atlas_shell
