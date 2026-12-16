// Helpers shared by the ca_ops_core*.cpp files.
#pragma once

#include "ca_ops_core.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace rp::dashboard::ca_overview_ops {

namespace detail_ca_ops_core {

using json_util::JsonArray;
using json_util::JsonValue;

inline const JsonArray* body_array(const std::string& body, JsonValue& holder) {
  if (!parse_json(body, holder)) return nullptr;
  return holder.as_array();
}

}  // namespace detail_ca_ops_core

}  // namespace rp::dashboard::ca_overview_ops
