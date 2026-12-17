#include "mpv_engine.hpp"

#include <algorithm>
#include <cstdlib>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "shortcuts.hpp"
#include "mpv_engine_detail.hpp"




namespace rp::dashboard::extract {
using namespace detail_mpv_engine;


std::vector<std::pair<int64_t, std::string>> MpvEngine::subtitle_tracks() const {
  std::vector<std::pair<int64_t, std::string>> out;
  if (!mpv_ || !api_) return out;
  auto get = [this](const std::string& name) -> std::string {
    char* v = api_->get_property_string(mpv_, name.c_str());
    if (!v) return {};
    std::string r(v);
    api_->free(v);
    return r;
  };
  int64_t count = 0;
  if (api_->get_property(mpv_, "track-list/count", MPV_FORMAT_INT64, &count) < 0) return out;
  for (int64_t i = 0; i < count; ++i) {
    const std::string base = "track-list/" + std::to_string(i) + "/";
    if (get(base + "type") != "sub") continue;
    const std::string id_s = get(base + "id");
    if (id_s.empty()) continue;
    std::string label = "#" + id_s;
    const std::string lang = get(base + "lang");
    const std::string title = get(base + "title");
    if (!lang.empty()) label += " " + lang;
    if (!title.empty()) label += " - " + title;
    out.emplace_back(std::stoll(id_s), label);
  }
  return out;
}

int64_t MpvEngine::current_subtitle_track() const {
  if (!mpv_ || !api_) return 0;
  int64_t id = 0;
  if (api_->get_property(mpv_, "sid", MPV_FORMAT_INT64, &id) < 0) return 0;  // "no"
  return id;
}

bool MpvEngine::set_subtitle_track(int64_t id) {
  if (!mpv_ || !api_) return false;
  if (id <= 0) return api_->set_property_string(mpv_, "sid", "no") >= 0;
  return api_->set_property(mpv_, "sid", MPV_FORMAT_INT64, &id) >= 0;
}

bool MpvEngine::set_ab_loop(std::optional<int64_t> a_ms, std::optional<int64_t> b_ms) {
  if (!mpv_ || !api_) return false;
  int rc_a = 0;
  int rc_b = 0;
  if (a_ms.has_value()) {
    const std::string s = format_seconds(*a_ms);
    rc_a = api_->set_property_string(mpv_, "ab-loop-a", s.c_str());
  } else {
    rc_a = api_->set_property_string(mpv_, "ab-loop-a", "no");
  }
  if (b_ms.has_value()) {
    const std::string s = format_seconds(*b_ms);
    rc_b = api_->set_property_string(mpv_, "ab-loop-b", s.c_str());
  } else {
    rc_b = api_->set_property_string(mpv_, "ab-loop-b", "no");
  }
  {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.ab_loop_a_ms = a_ms;
    state_.ab_loop_b_ms = b_ms;
  }
  return rc_a >= 0 && rc_b >= 0;
}

bool MpvEngine::clear_ab_loop() { return set_ab_loop(std::nullopt, std::nullopt); }

bool MpvEngine::grab_screenshot_raw_bgra(std::vector<uint8_t>& out_bgra, int& out_width,
                                         int& out_height) {
  if (!mpv_ || !api_) return false;
  const char* cmd[] = {"screenshot-raw", "video", nullptr};
  mpv_node result{};
  const int rc = api_->command_ret(mpv_, cmd, &result);
  if (rc < 0) {
    return false;
  }

  bool ok = false;
  if (result.format == MPV_FORMAT_NODE_MAP && result.u.list != nullptr) {
    int64_t w = 0;
    int64_t h = 0;
    int64_t stride = 0;
    const uint8_t* data = nullptr;
    size_t data_size = 0;
    for (int i = 0; i < result.u.list->num; ++i) {
      const char* key = result.u.list->keys[i];
      const mpv_node& val = result.u.list->values[i];
      if (!key) continue;
      if (std::strcmp(key, "w") == 0 && val.format == MPV_FORMAT_INT64) {
        w = val.u.int64;
      } else if (std::strcmp(key, "h") == 0 && val.format == MPV_FORMAT_INT64) {
        h = val.u.int64;
      } else if (std::strcmp(key, "stride") == 0 && val.format == MPV_FORMAT_INT64) {
        stride = val.u.int64;
      } else if (std::strcmp(key, "data") == 0 && val.format == MPV_FORMAT_BYTE_ARRAY &&
                 val.u.ba != nullptr) {
        data = static_cast<const uint8_t*>(val.u.ba->data);
        data_size = val.u.ba->size;
      }
    }
    if (w > 0 && h > 0 && stride >= w * 4 && data != nullptr &&
        data_size >= static_cast<size_t>(stride * h)) {
      out_width = static_cast<int>(w);
      out_height = static_cast<int>(h);
      out_bgra.resize(static_cast<size_t>(w * h * 4));
      for (int64_t row = 0; row < h; ++row) {
        std::memcpy(out_bgra.data() + static_cast<size_t>(row * w * 4),
                    data + static_cast<size_t>(row * stride), static_cast<size_t>(w * 4));
      }
      ok = true;
    }
  }
  api_->free_node_contents(&result);
  return ok;
}

int MpvEngine::poll_events(double first_timeout_sec) {
  if (!mpv_ || !api_) return 0;
  int processed = 0;
  double timeout = first_timeout_sec;
  while (true) {
    mpv_event* ev = api_->wait_event(mpv_, timeout);
    timeout = 0.0;
    if (!ev || ev->event_id == MPV_EVENT_NONE) {
      break;
    }
    handle_event(*ev);
    ++processed;
  }
  if (processed > 0) {
    std::function<void(const MpvSnapshot&)> cb;
    {
      std::lock_guard<std::mutex> lock(cb_mu_);
      cb = state_changed_cb_;
    }
    if (cb) {
      cb(snapshot());
    }
  }
  return processed;
}

void MpvEngine::handle_event(const mpv_event& ev) {
  std::lock_guard<std::mutex> lock(state_mu_);
  switch (ev.event_id) {
    case MPV_EVENT_START_FILE:
      ++state_.start_file_count;
      break;
    case MPV_EVENT_FILE_LOADED:
      ++state_.file_loaded_count;
      state_.loaded = true;
      state_.last_error.clear();
      refresh_metadata_locked();
      break;
    case MPV_EVENT_SEEK:
      ++state_.seek_count;
      state_.seeking = true;
      break;
    case MPV_EVENT_PLAYBACK_RESTART:
      ++state_.playback_restart_count;
      state_.seeking = false;
      refresh_metadata_locked();
      break;
    case MPV_EVENT_END_FILE:
      if (ev.data) {
        const auto* ef = static_cast<const mpv_event_end_file*>(ev.data);
        if (ef->reason == MPV_END_FILE_REASON_ERROR) {
          state_.last_error = std::string("Media Player Error: ") +
                              api_->error_string(ef->error);
          state_.loaded = false;
        }
      }
      break;
    case MPV_EVENT_PROPERTY_CHANGE:
      if (ev.data) {
        handle_property_change(*static_cast<const mpv_event_property*>(ev.data));
      }
      break;
    default:
      break;
  }
}

void MpvEngine::handle_property_change(const mpv_event_property& prop) {
  if (!prop.name || !prop.data) return;
  if (std::strcmp(prop.name, "time-pos") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double sec = *static_cast<const double*>(prop.data);
    if (std::isfinite(sec) && sec >= 0.0) {
      state_.time_pos_ms = static_cast<int64_t>(std::llround(sec * 1000.0));
    }
  } else if (std::strcmp(prop.name, "duration") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double sec = *static_cast<const double*>(prop.data);
    if (std::isfinite(sec) && sec >= 0.0) {
      state_.duration_ms = static_cast<int64_t>(std::llround(sec * 1000.0));
    }
  } else if (std::strcmp(prop.name, "pause") == 0 && prop.format == MPV_FORMAT_FLAG) {
    state_.paused = (*static_cast<const int*>(prop.data)) != 0;
  } else if (std::strcmp(prop.name, "eof-reached") == 0 && prop.format == MPV_FORMAT_FLAG) {
    state_.eof_reached = (*static_cast<const int*>(prop.data)) != 0;
  } else if (std::strcmp(prop.name, "speed") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double spd = *static_cast<const double*>(prop.data);
    if (std::isfinite(spd) && spd > 0.0) {
      state_.speed = spd;
    }
  } else if (std::strcmp(prop.name, "volume") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double vol = *static_cast<const double*>(prop.data);
    if (std::isfinite(vol)) {
      state_.volume = static_cast<int>(std::clamp(std::llround(vol), 0LL, 100LL));
    }
  } else if (std::strcmp(prop.name, "mute") == 0 && prop.format == MPV_FORMAT_FLAG) {
    state_.muted = (*static_cast<const int*>(prop.data)) != 0;
  } else if (std::strcmp(prop.name, "seeking") == 0 && prop.format == MPV_FORMAT_FLAG) {
    state_.seeking = (*static_cast<const int*>(prop.data)) != 0;
  } else if (std::strcmp(prop.name, "width") == 0 && prop.format == MPV_FORMAT_INT64) {
    state_.width = static_cast<int>(*static_cast<const int64_t*>(prop.data));
  } else if (std::strcmp(prop.name, "height") == 0 && prop.format == MPV_FORMAT_INT64) {
    state_.height = static_cast<int>(*static_cast<const int64_t*>(prop.data));
  } else if (std::strcmp(prop.name, "container-fps") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double f = *static_cast<const double*>(prop.data);
    if (std::isfinite(f) && f > 0.0) {
      state_.fps = f;
    }
  } else if (std::strcmp(prop.name, "estimated-vf-fps") == 0 && prop.format == MPV_FORMAT_DOUBLE) {
    const double f = *static_cast<const double*>(prop.data);
    if (state_.fps <= 0.0 && std::isfinite(f) && f > 0.0) {
      state_.fps = f;
    }
  }
}

void MpvEngine::refresh_metadata_locked() {
  if (!mpv_ || !api_) return;
  double d = 0.0;
  if (api_->get_property(mpv_, "duration", MPV_FORMAT_DOUBLE, &d) >= 0 &&
      std::isfinite(d) && d >= 0.0) {
    state_.duration_ms = static_cast<int64_t>(std::llround(d * 1000.0));
  }
  double t = 0.0;
  if (api_->get_property(mpv_, "time-pos", MPV_FORMAT_DOUBLE, &t) >= 0 &&
      std::isfinite(t) && t >= 0.0) {
    state_.time_pos_ms = static_cast<int64_t>(std::llround(t * 1000.0));
  }
  int64_t w = 0;
  int64_t h = 0;
  if (api_->get_property(mpv_, "width", MPV_FORMAT_INT64, &w) >= 0 && w > 0) {
    state_.width = static_cast<int>(w);
  }
  if (api_->get_property(mpv_, "height", MPV_FORMAT_INT64, &h) >= 0 && h > 0) {
    state_.height = static_cast<int>(h);
  }
  double fps = 0.0;
  if (api_->get_property(mpv_, "container-fps", MPV_FORMAT_DOUBLE, &fps) >= 0 &&
      std::isfinite(fps) && fps > 0.0) {
    state_.fps = fps;
  } else if (api_->get_property(mpv_, "estimated-vf-fps", MPV_FORMAT_DOUBLE, &fps) >= 0 &&
             std::isfinite(fps) && fps > 0.0) {
    state_.fps = fps;
  }
}

std::optional<int64_t> MpvEngine::query_time_pos_ms() const {
  if (!mpv_ || !api_) return std::nullopt;
  double sec = 0.0;
  if (api_->get_property(mpv_, "time-pos", MPV_FORMAT_DOUBLE, &sec) >= 0 &&
      std::isfinite(sec) && sec >= 0.0) {
    return static_cast<int64_t>(std::llround(sec * 1000.0));
  }
  return std::nullopt;
}

MpvSnapshot MpvEngine::snapshot() const {
  std::lock_guard<std::mutex> lock(state_mu_);
  return state_;
}

bool MpvEngine::set_video_height(int height) {
  if (!mpv_) return false;
  const std::string vf =
      height > 0 ? "lavfi=[scale=w=-2:h='min(ih," + std::to_string(height) + ")']" : std::string();
  return api_->set_property_string(mpv_, "vf", vf.c_str()) >= 0;
}

}  // namespace rp::dashboard::extract
