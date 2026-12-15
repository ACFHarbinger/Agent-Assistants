#pragma once

#include "mpv_engine.hpp"
#include <algorithm>
#include <cstdlib>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "shortcuts.hpp"

namespace rp::dashboard::extract {

namespace detail_mpv_engine {


inline std::string format_seconds(int64_t ms) {
  const double sec = static_cast<double>(std::max<int64_t>(0, ms)) / 1000.0;
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.6f", sec);
  return std::string(buf);
}

inline std::string format_signed_seconds(int64_t delta_ms) {
  const double sec = static_cast<double>(delta_ms) / 1000.0;
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.6f", sec);
  return std::string(buf);
}


}  // namespace detail_mpv_engine

}  // namespace rp::dashboard::extract
