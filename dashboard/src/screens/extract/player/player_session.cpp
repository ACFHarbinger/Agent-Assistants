#include "player_session.hpp"

#include "shortcuts.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <sstream>
#include "shortcuts.hpp"
#include "player_session_detail.hpp"




namespace rp::dashboard::extract {
using namespace detail_player_session;



std::string PlayerSession::basename_of(std::string_view path) {
  if (path.empty()) return "";
  size_t end = path.size();
  while (end > 1 && (path[end - 1] == '/' || path[end - 1] == '\\')) {
    --end;
  }
  size_t slash = path.find_last_of("/\\", end - 1);
  if (slash == std::string_view::npos) {
    return std::string(path.substr(0, end));
  }
  return std::string(path.substr(slash + 1, end - slash - 1));
}

void PlayerSession::sort_cuts(std::vector<CutRange>& cuts) {
  std::sort(cuts.begin(), cuts.end(), [](const CutRange& a, const CutRange& b) {
    return a.start_ms != b.start_ms ? a.start_ms < b.start_ms : a.end_ms < b.end_ms;
  });
}

void PlayerSession::sort_tags(std::vector<TimelineTag>& tags) {
  std::stable_sort(tags.begin(), tags.end(), [](const TimelineTag& a, const TimelineTag& b) {
    return a.time_ms < b.time_ms;
  });
}

void PlayerSession::snapshot_to_history(const PerVideoConfig& cfg) {
  if (!cfg.path.empty()) {
    history_[cfg.path] = cfg;
  }
}

int PlayerSession::open_or_activate(const std::string& path) {
  if (path.empty()) {
    return active_index_;
  }
  if (auto* cur = active()) {
    snapshot_to_history(*cur);
  }
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (tabs_[i].path == path) {
      active_index_ = static_cast<int>(i);
      return active_index_;
    }
  }

  PerVideoConfig cfg;
  if (auto it = history_.find(path); it != history_.end()) {
    cfg = it->second;
  } else {
    cfg.path = path;
    cfg.title = basename_of(path);
  }
  tabs_.push_back(std::move(cfg));
  active_index_ = static_cast<int>(tabs_.size()) - 1;
  return active_index_;
}

bool PlayerSession::switch_to(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) {
    return false;
  }
  if (auto* cur = active()) {
    snapshot_to_history(*cur);
  }
  active_index_ = index;
  return true;
}

OperationResult PlayerSession::close_tab(int index) {
  if (tabs_.empty()) {
    return {false, "No active video."};
  }
  if (tabs_.size() <= 1) {
    return {false, "Cannot close the last active video."};
  }
  if (index < 0 || index >= static_cast<int>(tabs_.size())) {
    return {false, "Tab index out of range."};
  }

  snapshot_to_history(tabs_[static_cast<size_t>(index)]);
  tabs_.erase(tabs_.begin() + index);

  if (active_index_ >= static_cast<int>(tabs_.size())) {
    active_index_ = static_cast<int>(tabs_.size()) - 1;
  } else if (index < active_index_) {
    --active_index_;
  }
  return {true, ""};
}

void PlayerSession::close_other_tabs(int keep_index) {
  if (keep_index < 0 || keep_index >= static_cast<int>(tabs_.size())) {
    return;
  }
  for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
    if (i != keep_index) {
      snapshot_to_history(tabs_[static_cast<size_t>(i)]);
    }
  }
  PerVideoConfig kept = std::move(tabs_[static_cast<size_t>(keep_index)]);
  tabs_.clear();
  tabs_.push_back(std::move(kept));
  active_index_ = 0;
}

PerVideoConfig* PlayerSession::active() {
  if (active_index_ < 0 || active_index_ >= static_cast<int>(tabs_.size())) {
    return nullptr;
  }
  return &tabs_[static_cast<size_t>(active_index_)];
}

const PerVideoConfig* PlayerSession::active() const {
  if (active_index_ < 0 || active_index_ >= static_cast<int>(tabs_.size())) {
    return nullptr;
  }
  return &tabs_[static_cast<size_t>(active_index_)];
}

void PlayerSession::set_start_ms(int64_t ms) {
  if (auto* cur = active()) {
    cur->start_ms = std::max<int64_t>(0, ms);
    snapshot_to_history(*cur);
  }
}

void PlayerSession::set_end_ms(int64_t ms) {
  if (auto* cur = active()) {
    cur->end_ms = std::max<int64_t>(0, ms);
    snapshot_to_history(*cur);
  }
}

void PlayerSession::clear_range() {
  if (auto* cur = active()) {
    cur->start_ms.reset();
    cur->end_ms.reset();
    snapshot_to_history(*cur);
  }
}

bool PlayerSession::has_valid_range() const {
  const auto* cur = active();
  if (!cur || !cur->start_ms.has_value() || !cur->end_ms.has_value()) {
    return false;
  }
  return *cur->end_ms > *cur->start_ms;
}

std::vector<CutRange> PlayerSession::compute_keep_regions(int64_t start_ms, int64_t end_ms,
                                                          const std::vector<CutRange>& cuts) {
  if (end_ms <= start_ms) {
    return {};
  }
  // Clip and sort cuts overlapping [start_ms, end_ms].
  std::vector<CutRange> clipped;
  for (const auto& c : cuts) {
    const int64_t a = std::max(start_ms, c.start_ms);
    const int64_t b = std::min(end_ms, c.end_ms);
    if (b > a) {
      clipped.push_back(CutRange{a, b});
    }
  }
  std::sort(clipped.begin(), clipped.end(), [](const CutRange& x, const CutRange& y) {
    return x.start_ms != y.start_ms ? x.start_ms < y.start_ms : x.end_ms < y.end_ms;
  });

  // Merge overlapping/adjacent cuts.
  std::vector<CutRange> merged;
  for (const auto& c : clipped) {
    if (merged.empty() || c.start_ms > merged.back().end_ms) {
      merged.push_back(c);
    } else {
      merged.back().end_ms = std::max(merged.back().end_ms, c.end_ms);
    }
  }

  std::vector<CutRange> keeps;
  int64_t cursor = start_ms;
  for (const auto& c : merged) {
    if (c.start_ms > cursor) {
      keeps.push_back(CutRange{cursor, c.start_ms});
    }
    cursor = std::max(cursor, c.end_ms);
  }
  if (cursor < end_ms) {
    keeps.push_back(CutRange{cursor, end_ms});
  }
  return keeps;
}

std::vector<CutRange> PlayerSession::keep_regions_ms() const {
  if (!has_valid_range()) {
    return {};
  }
  const auto* cur = active();
  return compute_keep_regions(*cur->start_ms, *cur->end_ms, cur->cuts);
}

int64_t PlayerSession::effective_range_duration_ms() const {
  int64_t total = 0;
  for (const auto& seg : keep_regions_ms()) {
    total += (seg.end_ms - seg.start_ms);
  }
  return total;
}

OperationResult PlayerSession::add_cut(int64_t start_ms, int64_t end_ms) {
  auto* cur = active();
  if (!cur) {
    return {false, "No active video."};
  }
  if (start_ms < 0 || end_ms <= start_ms) {
    return {false, "Start time must be before end time."};
  }
  cur->cuts.push_back(CutRange{start_ms, end_ms});
  sort_cuts(cur->cuts);
  snapshot_to_history(*cur);
  return {true, ""};
}

OperationResult PlayerSession::add_cut_from_range() {
  if (!has_valid_range()) {
    return {false, "Set a valid range (Start < End) before adding a cut from range."};
  }
  const auto* cur = active();
  return add_cut(*cur->start_ms, *cur->end_ms);
}

OperationResult PlayerSession::edit_cut(size_t index, int64_t start_ms, int64_t end_ms) {
  auto* cur = active();
  if (!cur || index >= cur->cuts.size()) {
    return {false, "Cut index out of range."};
  }
  if (start_ms < 0 || end_ms <= start_ms) {
    return {false, "Start time must be before end time."};
  }
  cur->cuts[index] = CutRange{start_ms, end_ms};
  sort_cuts(cur->cuts);
  snapshot_to_history(*cur);
  return {true, ""};
}

bool PlayerSession::remove_cut(size_t index) {
  auto* cur = active();
  if (!cur || index >= cur->cuts.size()) {
    return false;
  }
  cur->cuts.erase(cur->cuts.begin() + static_cast<std::ptrdiff_t>(index));
  snapshot_to_history(*cur);
  return true;
}

void PlayerSession::clear_cuts() {
  if (auto* cur = active()) {
    cur->cuts.clear();
    snapshot_to_history(*cur);
  }
}

TimelineTag PlayerSession::add_tag(int64_t time_ms, std::string label) {
  auto* cur = active();
  const int64_t clamped = std::max<int64_t>(0, time_ms);
  if (!cur) {
    return TimelineTag{std::move(label), clamped};
  }
  if (label.empty()) {
    label = "Tag " + std::to_string(cur->tags.size() + 1);
  }
  TimelineTag tag{label, clamped};
  cur->tags.push_back(tag);
  sort_tags(cur->tags);
  snapshot_to_history(*cur);
  return tag;
}

OperationResult PlayerSession::edit_tag(size_t index, std::string label, int64_t time_ms) {
  auto* cur = active();
  if (!cur || index >= cur->tags.size()) {
    return {false, "Tag index out of range."};
  }
  if (label.empty()) {
    return {false, "Tag label cannot be empty."};
  }
  if (time_ms < 0) {
    return {false, "Tag time must be non-negative."};
  }
  cur->tags[index].label = std::move(label);
  cur->tags[index].time_ms = time_ms;
  sort_tags(cur->tags);
  snapshot_to_history(*cur);
  return {true, ""};
}

bool PlayerSession::remove_tag(size_t index) {
  auto* cur = active();
  if (!cur || index >= cur->tags.size()) {
    return false;
  }
  cur->tags.erase(cur->tags.begin() + static_cast<std::ptrdiff_t>(index));
  snapshot_to_history(*cur);
  return true;
}

void PlayerSession::clear_tags() {
  if (auto* cur = active()) {
    cur->tags.clear();
    snapshot_to_history(*cur);
  }
}

void PlayerSession::set_ab_a(int64_t ms) {
  auto* cur = active();
  if (!cur) return;
  const int64_t val = std::max<int64_t>(0, ms);
  cur->ab_loop.a_ms = val;
  if (cur->ab_loop.b_ms.has_value()) {
    if (*cur->ab_loop.b_ms < val) {
      std::swap(*cur->ab_loop.a_ms, *cur->ab_loop.b_ms);
    }
    cur->ab_loop.enabled = (*cur->ab_loop.b_ms > *cur->ab_loop.a_ms);
  }
  snapshot_to_history(*cur);
}

void PlayerSession::set_ab_b(int64_t ms) {
  auto* cur = active();
  if (!cur) return;
  const int64_t val = std::max<int64_t>(0, ms);
  cur->ab_loop.b_ms = val;
  if (cur->ab_loop.a_ms.has_value()) {
    if (val < *cur->ab_loop.a_ms) {
      std::swap(*cur->ab_loop.a_ms, *cur->ab_loop.b_ms);
    }
    cur->ab_loop.enabled = (*cur->ab_loop.b_ms > *cur->ab_loop.a_ms);
  }
  snapshot_to_history(*cur);
}

void PlayerSession::toggle_ab_loop() {
  auto* cur = active();
  if (!cur) return;
  if (cur->ab_loop.a_ms.has_value() && cur->ab_loop.b_ms.has_value() &&
      *cur->ab_loop.b_ms > *cur->ab_loop.a_ms) {
    cur->ab_loop.enabled = !cur->ab_loop.enabled;
  } else {
    cur->ab_loop.enabled = false;
  }
  snapshot_to_history(*cur);
}

void PlayerSession::clear_ab_loop() {
  auto* cur = active();
  if (!cur) return;
  cur->ab_loop.a_ms.reset();
  cur->ab_loop.b_ms.reset();
  cur->ab_loop.enabled = false;
  snapshot_to_history(*cur);
}

std::string PlayerSession::to_json() const {
  std::ostringstream os;
  os.imbue(std::locale::classic());
  os << "{\"version\":1,"
     << "\"active_index\":" << active_index_ << ","
     << "\"prefs\":{"
     << "\"wheel_seek_ms\":" << prefs_.wheel_seek_ms << ","
     << "\"skip_amount\":" << prefs_.skip_amount << ","
     << "\"skip_unit\":" << json_escape(to_string(prefs_.skip_unit)) << ","
     << "\"time_format\":" << json_escape(to_string(prefs_.time_format)) << ","
     << "\"player_size\":" << json_escape(prefs_.player_size) << ","
     << "\"vertical_player\":" << (prefs_.vertical_player ? "true" : "false") << ","
     << "\"video_height\":" << prefs_.video_height
     << "},\"tabs\":[";
  for (size_t i = 0; i < tabs_.size(); ++i) {
    if (i > 0) os << ",";
    write_video_json(os, tabs_[i]);
  }
  os << "]}";
  return os.str();
}

bool PlayerSession::from_json(std::string_view json) {
  JsonValue root;
  JsonParser parser(json);
  if (!parser.parse(root) || root.type != JsonValue::Type::Object) {
    return false;
  }

  PlayerPreferences new_prefs;
  if (const auto* p = root.find("prefs"); p && p->type == JsonValue::Type::Object) {
    if (auto v = read_opt_i64(p->find("wheel_seek_ms"))) {
      new_prefs.wheel_seek_ms = std::clamp<int64_t>(*v, kMinWheelSeekMs, kMaxWheelSeekMs);
    }
    if (auto* v = p->find("skip_amount"); v && v->type == JsonValue::Type::Number && v->num_val > 0) {
      new_prefs.skip_amount = v->num_val;
    }
    if (auto* v = p->find("skip_unit"); v && v->type == JsonValue::Type::String) {
      new_prefs.skip_unit = parse_skip_unit(v->str_val);
    }
    if (auto* v = p->find("time_format"); v && v->type == JsonValue::Type::String) {
      new_prefs.time_format = parse_time_display_format(v->str_val);
    }
    if (auto* v = p->find("player_size"); v && v->type == JsonValue::Type::String && !v->str_val.empty()) {
      new_prefs.player_size = v->str_val;
    }
    if (auto* v = p->find("vertical_player"); v && v->type == JsonValue::Type::Bool) {
      new_prefs.vertical_player = v->bool_val;
    }
    if (auto v = read_opt_i64(p->find("video_height")); v && *v >= 144 && *v <= 4320) {
      new_prefs.video_height = static_cast<int>(*v);
    }
  }

  std::vector<PerVideoConfig> new_tabs;
  if (const auto* arr = root.find("tabs"); arr && arr->type == JsonValue::Type::Array) {
    for (const auto& elem : arr->arr_val) {
      if (elem.type == JsonValue::Type::Object) {
        PerVideoConfig cfg = video_from_json(elem);
        if (!cfg.path.empty()) {
          sort_cuts(cfg.cuts);
          sort_tags(cfg.tags);
          new_tabs.push_back(std::move(cfg));
        }
      }
    }
  }

  int new_active = -1;
  if (!new_tabs.empty()) {
    new_active = 0;
    if (auto v = read_opt_i64(root.find("active_index"))) {
      if (*v >= 0 && *v < static_cast<int64_t>(new_tabs.size())) {
        new_active = static_cast<int>(*v);
      }
    }
  }

  prefs_ = std::move(new_prefs);
  tabs_ = std::move(new_tabs);
  active_index_ = new_active;
  history_.clear();
  for (const auto& t : tabs_) {
    history_[t.path] = t;
  }
  return true;
}

}  // namespace rp::dashboard::extract
