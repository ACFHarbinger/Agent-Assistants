#include "daily_sketch_model.hpp"

namespace rp::dashboard::daily_sketch {

bool parse_store(const json_lite::Value& root, Store& out) {
  if (!root.is_object()) return false;
  out = Store{};
  out.notice = root.string_or("notice");
  out.today = root.string_or("today");
  out.timer_seconds = root.int_or("timer_seconds");
  out.generated = root.bool_or("generated", false);
  out.filled_by_agent = root.bool_or("filled_by_agent", false);
  const auto* day = root.find("day");
  if (!day || !day->is_object()) return false;
  out.day.date = day->string_or("date");
  out.day.prompt = day->string_or("prompt");
  out.day.timer_seconds = day->int_or("timer_seconds", out.timer_seconds);
  out.day.saved = day->bool_or("saved", false);
  out.day.saved_at = day->string_or("saved_at");
  out.day.drawn_by = day->string_or("drawn_by");
  if (const auto* gallery = root.find("gallery")) {
    if (!gallery->is_array()) return false;
    for (const auto& row : gallery->arr_val) {
      if (!row.is_object()) return false;
      GalleryItem item;
      item.date = row.string_or("date");
      item.prompt = row.string_or("prompt");
      item.saved_at = row.string_or("saved_at");
      item.drawn_by = row.string_or("drawn_by");
      item.bytes = row.int_or("bytes");
      if (item.drawn_by != "cross") return false;
      out.gallery.push_back(item);
    }
  }
  return true;
}

std::string format_timer(int64_t remaining_seconds) {
  if (remaining_seconds < 0) remaining_seconds = 0;
  const int64_t minutes = remaining_seconds / 60;
  const int64_t seconds = remaining_seconds % 60;
  std::string out;
  if (minutes < 10) out.push_back('0');
  out += std::to_string(minutes);
  out.push_back(':');
  if (seconds < 10) out.push_back('0');
  out += std::to_string(seconds);
  return out;
}

std::string image_path(const std::string& date) {
  return "/daily-sketch/image?date=" + date;
}

}  // namespace rp::dashboard::daily_sketch
