#pragma once

// Qt-free core for the daily sketch (#655).
// Parses GET /daily-sketch. Never invents a drawing or fills the gallery.

#include <cstdint>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::daily_sketch {

struct GalleryItem {
  std::string date;
  std::string prompt;
  std::string saved_at;
  std::string drawn_by;
  int64_t bytes = 0;
};

struct DayState {
  std::string date;
  std::string prompt;
  int64_t timer_seconds = 0;
  bool saved = false;
  std::string saved_at;
  std::string drawn_by;
};

struct Store {
  std::string notice;
  std::string today;
  int64_t timer_seconds = 0;
  DayState day;
  std::vector<GalleryItem> gallery;
  bool generated = false;
  bool filled_by_agent = false;
};

bool parse_store(const json_lite::Value& root, Store& out);

std::string format_timer(int64_t remaining_seconds);

std::string image_path(const std::string& date);

}  // namespace rp::dashboard::daily_sketch
