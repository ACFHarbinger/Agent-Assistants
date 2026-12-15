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



MpvEngine::~MpvEngine() { shutdown(); }

bool MpvEngine::init(const MpvEngineOptions& opts, std::string* error_out) {
  shutdown();

  std::string load_err;
  api_ = load_mpv_api(&load_err);
  if (!api_) {
    if (error_out) *error_out = load_err;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = load_err;
    return false;
  }

  // libmpv requires C numeric locale (especially when hosted inside Qt).
  std::setlocale(LC_NUMERIC, "C");

  mpv_ = api_->create();
  if (!mpv_) {
    const std::string msg = "mpv_create() failed";
    if (error_out) *error_out = msg;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = msg;
    return false;
  }

  // Core native player options: direct file playback, exact seeks, never close at EOF.
  api_->set_option_string(mpv_, "config", "no");
  api_->set_option_string(mpv_, "terminal", "no");
  api_->set_option_string(mpv_, "osc", "no");
  api_->set_option_string(mpv_, "osd-level", "0");
  api_->set_option_string(mpv_, "ytdl", "no");
  api_->set_option_string(mpv_, "input-default-bindings", "no");
  api_->set_option_string(mpv_, "input-vo-keyboard", "no");
  api_->set_option_string(mpv_, "hr-seek", "yes");
  api_->set_option_string(mpv_, "hr-seek-framedrop", "no");
  api_->set_option_string(mpv_, "keep-open", "yes");
  api_->set_option_string(mpv_, "idle", "yes");
  api_->set_option_string(mpv_, "vo", opts.vo.c_str());
  api_->set_option_string(mpv_, "ao", opts.ao.c_str());
  {
    const char* env_hwdec = std::getenv("RP_DASHBOARD_HWDEC");
    const std::string hw = (env_hwdec && *env_hwdec) ? env_hwdec : opts.hwdec;
    api_->set_option_string(mpv_, "hwdec", hw.c_str());
  }
  if (opts.subtitles_off) {
    api_->set_option_string(mpv_, "sid", "no");
    api_->set_option_string(mpv_, "sub-auto", "no");
  }
  api_->set_option_string(mpv_, "pause", "yes");

  const int init_vol = std::clamp(opts.start_volume, 0, 100);
  const std::string vol_str = std::to_string(init_vol);
  api_->set_option_string(mpv_, "volume", vol_str.c_str());
  api_->set_option_string(mpv_, "mute", opts.start_muted ? "yes" : "no");

  const int rc = api_->initialize(mpv_);
  if (rc < 0) {
    const std::string msg =
        std::string("mpv_initialize() failed: ") + api_->error_string(rc);
    api_->terminate_destroy(mpv_);
    mpv_ = nullptr;
    if (error_out) *error_out = msg;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = msg;
    return false;
  }

  api_->observe_property(mpv_, 1, "time-pos", MPV_FORMAT_DOUBLE);
  api_->observe_property(mpv_, 2, "duration", MPV_FORMAT_DOUBLE);
  api_->observe_property(mpv_, 3, "pause", MPV_FORMAT_FLAG);
  api_->observe_property(mpv_, 4, "eof-reached", MPV_FORMAT_FLAG);
  api_->observe_property(mpv_, 5, "speed", MPV_FORMAT_DOUBLE);
  api_->observe_property(mpv_, 6, "volume", MPV_FORMAT_DOUBLE);
  api_->observe_property(mpv_, 7, "mute", MPV_FORMAT_FLAG);
  api_->observe_property(mpv_, 8, "seeking", MPV_FORMAT_FLAG);
  api_->observe_property(mpv_, 9, "width", MPV_FORMAT_INT64);
  api_->observe_property(mpv_, 10, "height", MPV_FORMAT_INT64);
  api_->observe_property(mpv_, 11, "container-fps", MPV_FORMAT_DOUBLE);
  api_->observe_property(mpv_, 12, "estimated-vf-fps", MPV_FORMAT_DOUBLE);

  api_->set_wakeup_callback(mpv_, &MpvEngine::on_mpv_wakeup, this);

  {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_ = MpvSnapshot{};
    state_.initialized = true;
    state_.volume = init_vol;
    state_.muted = opts.start_muted;
  }
  return true;
}

void MpvEngine::shutdown() {
  destroy_render_context();
  if (mpv_ && api_) {
    api_->set_wakeup_callback(mpv_, nullptr, nullptr);
    api_->terminate_destroy(mpv_);
    mpv_ = nullptr;
  }
  std::lock_guard<std::mutex> lock(state_mu_);
  state_.initialized = false;
  state_.loaded = false;
}

unsigned long MpvEngine::client_api_version() const {
  return api_ && api_->client_api_version ? api_->client_api_version() : 0;
}

bool MpvEngine::init_opengl_render(void* (*get_proc_address)(void*, const char*), void* ctx,
                                   std::string* error_out) {
  if (!mpv_ || !api_) {
    if (error_out) *error_out = "MpvEngine not initialized";
    return false;
  }
  destroy_render_context();

  mpv_opengl_init_params gl_init{};
  gl_init.get_proc_address = get_proc_address;
  gl_init.get_proc_address_ctx = ctx;

  mpv_render_param params[] = {
      {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
      {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl_init},
      {MPV_RENDER_PARAM_INVALID, nullptr},
  };

  const int rc = api_->render_context_create(&render_ctx_, mpv_, params);
  if (rc < 0 || !render_ctx_) {
    const std::string msg =
        std::string("mpv_render_context_create(opengl) failed: ") + api_->error_string(rc);
    render_ctx_ = nullptr;
    if (error_out) *error_out = msg;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = msg;
    return false;
  }
  render_is_sw_ = false;
  api_->render_context_set_update_callback(render_ctx_, &MpvEngine::on_mpv_render_update, this);
  return true;
}

bool MpvEngine::init_sw_render(std::string* error_out) {
  if (!mpv_ || !api_) {
    if (error_out) *error_out = "MpvEngine not initialized";
    return false;
  }
  destroy_render_context();

  mpv_render_param params[] = {
      {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_SW)},
      {MPV_RENDER_PARAM_INVALID, nullptr},
  };

  const int rc = api_->render_context_create(&render_ctx_, mpv_, params);
  if (rc < 0 || !render_ctx_) {
    const std::string msg =
        std::string("mpv_render_context_create(sw) failed: ") + api_->error_string(rc);
    render_ctx_ = nullptr;
    if (error_out) *error_out = msg;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = msg;
    return false;
  }
  render_is_sw_ = true;
  api_->render_context_set_update_callback(render_ctx_, &MpvEngine::on_mpv_render_update, this);
  return true;
}

void MpvEngine::destroy_render_context() {
  if (render_ctx_ && api_) {
    api_->render_context_set_update_callback(render_ctx_, nullptr, nullptr);
    api_->render_context_free(render_ctx_);
    render_ctx_ = nullptr;
    render_is_sw_ = false;
  }
}

bool MpvEngine::render_update_needed() const {
  if (!render_ctx_ || !api_) return false;
  const uint64_t flags = api_->render_context_update(render_ctx_);
  return (flags & MPV_RENDER_UPDATE_FRAME) != 0;
}

bool MpvEngine::render_opengl(int fbo, int width, int height, bool flip_y) {
  if (!render_ctx_ || !api_ || render_is_sw_ || width <= 0 || height <= 0) {
    return false;
  }
  mpv_opengl_fbo mpfbo{fbo, width, height, 0};
  int flip = flip_y ? 1 : 0;
  mpv_render_param params[] = {
      {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
      {MPV_RENDER_PARAM_FLIP_Y, &flip},
      {MPV_RENDER_PARAM_INVALID, nullptr},
  };
  return api_->render_context_render(render_ctx_, params) >= 0;
}

bool MpvEngine::render_sw_bgra(int width, int height, std::vector<uint8_t>& out_bgra) {
  if (!render_ctx_ || !api_ || !render_is_sw_ || width <= 0 || height <= 0) {
    return false;
  }
  const size_t stride = static_cast<size_t>(width) * 4;
  out_bgra.assign(stride * static_cast<size_t>(height), 0);
  int size[2] = {width, height};
  char fmt[] = "bgra";
  size_t stride_val = stride;
  mpv_render_param params[] = {
      {MPV_RENDER_PARAM_SW_SIZE, size},
      {MPV_RENDER_PARAM_SW_FORMAT, fmt},
      {MPV_RENDER_PARAM_SW_STRIDE, &stride_val},
      {MPV_RENDER_PARAM_SW_POINTER, out_bgra.data()},
      {MPV_RENDER_PARAM_INVALID, nullptr},
  };
  const int rc = api_->render_context_render(render_ctx_, params);
  if (rc >= 0) {
    api_->render_context_report_swap(render_ctx_);
    return true;
  }
  return false;
}

void MpvEngine::report_swap() {
  if (render_ctx_ && api_) {
    api_->render_context_report_swap(render_ctx_);
  }
}

void MpvEngine::set_render_update_callback(std::function<void()> cb) {
  std::lock_guard<std::mutex> lock(cb_mu_);
  render_update_cb_ = std::move(cb);
}

void MpvEngine::set_wakeup_callback(std::function<void()> cb) {
  std::lock_guard<std::mutex> lock(cb_mu_);
  wakeup_cb_ = std::move(cb);
}

void MpvEngine::set_state_changed_callback(std::function<void(const MpvSnapshot&)> cb) {
  std::lock_guard<std::mutex> lock(cb_mu_);
  state_changed_cb_ = std::move(cb);
}

void MpvEngine::on_mpv_render_update(void* ctx) {
  auto* self = static_cast<MpvEngine*>(ctx);
  std::function<void()> cb;
  {
    std::lock_guard<std::mutex> lock(self->cb_mu_);
    cb = self->render_update_cb_;
  }
  if (cb) cb();
}

void MpvEngine::on_mpv_wakeup(void* ctx) {
  auto* self = static_cast<MpvEngine*>(ctx);
  std::function<void()> cb;
  {
    std::lock_guard<std::mutex> lock(self->cb_mu_);
    cb = self->wakeup_cb_;
  }
  if (cb) cb();
}

bool MpvEngine::open_file(const std::string& path, bool start_paused, int64_t initial_pos_ms,
                          std::string* error_out) {
  if (!mpv_ || !api_) {
    if (error_out) *error_out = "MpvEngine not initialized";
    return false;
  }
  if (path.empty()) {
    if (error_out) *error_out = "Empty video path";
    return false;
  }

  int pause_flag = start_paused ? 1 : 0;
  api_->set_property(mpv_, "pause", MPV_FORMAT_FLAG, &pause_flag);

  // Set start offset before loadfile so libmpv seeks directly on demux open.
  if (initial_pos_ms > 0) {
    const std::string start_opt = format_seconds(initial_pos_ms);
    api_->set_property_string(mpv_, "start", start_opt.c_str());
  } else {
    api_->set_property_string(mpv_, "start", "none");
  }

  const std::string header =
      http_authorization_.empty() ? std::string() : "Authorization: " + http_authorization_;
  api_->set_property_string(mpv_, "http-header-fields", header.c_str());

  const char* cmd[] = {"loadfile", path.c_str(), "replace", nullptr};
  const int rc = api_->command(mpv_, cmd);
  if (rc < 0) {
    const std::string msg =
        std::string("loadfile failed: ") + api_->error_string(rc);
    if (error_out) *error_out = msg;
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.last_error = msg;
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.current_path = path;
    state_.loaded = false;
    state_.paused = start_paused;
    state_.eof_reached = false;
    state_.time_pos_ms = std::max<int64_t>(0, initial_pos_ms);
    state_.last_error.clear();
  }
  return true;
}

bool MpvEngine::stop() {
  if (!mpv_ || !api_) return false;
  const char* cmd[] = {"stop", nullptr};
  const int rc = api_->command(mpv_, cmd);
  {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.loaded = false;
    state_.current_path.clear();
    state_.time_pos_ms = 0;
    state_.duration_ms = 0;
  }
  return rc >= 0;
}

bool MpvEngine::play() {
  if (!mpv_ || !api_) return false;
  // If parked at EOF with keep-open=yes, rewind to start (or A-loop start) before resuming.
  int eof = 0;
  if (api_->get_property(mpv_, "eof-reached", MPV_FORMAT_FLAG, &eof) >= 0 && eof != 0) {
    int64_t restart_ms = 0;
    {
      std::lock_guard<std::mutex> lock(state_mu_);
      if (state_.ab_loop_a_ms.has_value()) {
        restart_ms = *state_.ab_loop_a_ms;
      }
    }
    seek_absolute_ms(restart_ms, true);
  }
  return set_paused(false);
}

bool MpvEngine::pause() { return set_paused(true); }

bool MpvEngine::set_paused(bool paused) {
  if (!mpv_ || !api_) return false;
  int flag = paused ? 1 : 0;
  const int rc = api_->set_property(mpv_, "pause", MPV_FORMAT_FLAG, &flag);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.paused = paused;
  }
  return rc >= 0;
}

bool MpvEngine::toggle_pause() {
  bool currently_paused = true;
  {
    std::lock_guard<std::mutex> lock(state_mu_);
    currently_paused = state_.paused;
  }
  return currently_paused ? play() : pause();
}

bool MpvEngine::seek_absolute_ms(int64_t ms, bool exact) {
  if (!mpv_ || !api_) return false;
  int64_t target = std::max<int64_t>(0, ms);
  {
    std::lock_guard<std::mutex> lock(state_mu_);
    if (state_.duration_ms > 0) {
      target = std::min(target, state_.duration_ms);
    }
  }
  const std::string sec = format_seconds(target);
  const char* mode = exact ? "absolute+exact" : "absolute+keyframes";
  const char* cmd[] = {"seek", sec.c_str(), mode, nullptr};
  const int rc = api_->command(mpv_, cmd);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.time_pos_ms = target;
    state_.eof_reached = false;
  }
  return rc >= 0;
}

bool MpvEngine::seek_relative_ms(int64_t delta_ms, bool exact) {
  if (!mpv_ || !api_) return false;
  const std::string sec = format_signed_seconds(delta_ms);
  const char* mode = exact ? "relative+exact" : "relative+keyframes";
  const char* cmd[] = {"seek", sec.c_str(), mode, nullptr};
  const int rc = api_->command(mpv_, cmd);
  return rc >= 0;
}

bool MpvEngine::frame_step() {
  if (!mpv_ || !api_) return false;
  const char* cmd[] = {"frame-step", nullptr};
  const int rc = api_->command(mpv_, cmd);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.paused = true;
  }
  return rc >= 0;
}

bool MpvEngine::frame_back_step() {
  if (!mpv_ || !api_) return false;
  const char* cmd[] = {"frame-back-step", nullptr};
  const int rc = api_->command(mpv_, cmd);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.paused = true;
  }
  return rc >= 0;
}

bool MpvEngine::set_speed(double speed) {
  if (!mpv_ || !api_) return false;
  double clamped = clamp_playback_speed(speed);
  const int rc = api_->set_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &clamped);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.speed = clamped;
  }
  return rc >= 0;
}

bool MpvEngine::set_volume(int volume) {
  if (!mpv_ || !api_) return false;
  const int clamped = std::clamp(volume, 0, 100);
  double vol_d = static_cast<double>(clamped);
  const int rc = api_->set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &vol_d);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.volume = clamped;
  }
  return rc >= 0;
}

bool MpvEngine::set_muted(bool muted) {
  if (!mpv_ || !api_) return false;
  int flag = muted ? 1 : 0;
  const int rc = api_->set_property(mpv_, "mute", MPV_FORMAT_FLAG, &flag);
  if (rc >= 0) {
    std::lock_guard<std::mutex> lock(state_mu_);
    state_.muted = muted;
  }
  return rc >= 0;
}

}  // namespace rp::dashboard::extract
