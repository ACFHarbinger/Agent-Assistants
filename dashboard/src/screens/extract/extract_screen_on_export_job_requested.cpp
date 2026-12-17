#include "screens/extract/extract_screen.hpp"
#include "screens/extract/export/frame_picker_dialog.hpp"
#include <QDateTime>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include "net/api_client.hpp"
#include "core/settings_store.hpp"
#include "ui/frame/layout_store.hpp"
#include "extract_screen_detail.hpp"






namespace rp::dashboard {
using namespace detail_extract_screen;


void ExtractScreenWidget::on_export_job_requested(const QString& format,
                                                  const QString& json_payload) {
  const auto kind =
      (format == "gif") ? extract::RecentRunKind::Gif : extract::RecentRunKind::Mp4;
  recents_panel_->record_run(kind, options_panel_->options(), options_panel_->settings(),
                             current_iso_utc(), 0, player_->duration_ms());
  const bool from_queue = std::exchange(dispatching_from_queue_, false);
  if (!api_) {
    set_run_status("Export " + format.toUpper() + ": control API not connected");
    return;
  }
  set_run_status("Exporting " + format.toUpper() + "...");
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/extract/export-job", parse_qjson_object(json_payload),
                  [self, format, from_queue](const ApiResponse& resp) {
                    if (!self) return;
                    if (!resp.ok) {
                      self->set_run_status("Export " + format + " failed: " +
                                                           resp.error);
                      self->set_status("Export " + format + " failed: " + resp.error);
                      return;
                    }
                    const QString id = extract_job_id(resp.json.object());
                    if (from_queue) self->queue_panel_->note_dispatched_job(id.toStdString());
                    self->active_export_id_ = id.toStdString();
                    self->last_export_job_id_ = self->active_export_id_;
                    self->set_run_status("Queued " + format.toUpper() +
                                                         " export: " + id);
                    self->set_status("Queued " + format.toUpper() + " export " + id);
                    self->job_poll_timer_->start();
                    self->poll_server_jobs();
                  });
}

void ExtractScreenWidget::on_hold_current_requested(extract::HoldKind kind) {
  queue_panel_->add_hold_item(options_panel_->options(), kind, player_->duration_ms(),
                              current_iso_utc());
  // The view stays where it is; the status line says the item was queued.
  const QString what = kind == extract::HoldKind::ExportGif   ? QString("GIF")
                       : kind == extract::HoldKind::ExportMp4 ? QString("MP4")
                                                              : QString("Extract");
  set_status(QString("Added %1 to queue (%2 on hold).")
                 .arg(what)
                 .arg(queue_panel_->model().hold_items().size()));
}

void ExtractScreenWidget::on_start_hold_item(const extract::HoldItem& item) {
  const auto settings = options_panel_->settings();
  dispatching_from_queue_ = true;
  if (item.kind == extract::HoldKind::Extract) {
    on_extract_requested(QString::fromStdString(
        json_util::json_stringify(extract::build_extract_job_body(item.options, settings))));
  } else {
    const auto fmt = (item.kind == extract::HoldKind::ExportGif) ? extract::ExportFormat::Gif
                                                                 : extract::ExportFormat::Mp4;
    on_export_job_requested(
        QString::fromStdString(extract::to_string(fmt)),
        QString::fromStdString(json_util::json_stringify(
            extract::build_export_job_payload(item.options, fmt, item.video_duration_ms, settings))));
  }
}

void ExtractScreenWidget::on_cancel_server_job(const QString& job_id) {
  if (!api_) return;
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/jobs/pipeline/" + job_id + "/cancel", QJsonObject{},
                  [self, job_id](const ApiResponse& resp) {
                    if (!self) return;
                    if (!resp.ok) self->set_status("Cancel failed: " + resp.error);
                    else self->set_status("Cancelled job " + job_id);
                    self->poll_server_jobs();
                  });
}

void ExtractScreenWidget::on_load_job_config(const extract::ExtractOptionsState& opts) {
  options_panel_->set_options(opts);
  export_panel_->set_options(opts);
  sync_output_row();
  if (!opts.source.empty()) {
    if (opts.source_is_folder) open_episode_folder(QString::fromStdString(opts.source), true);
    else open_video_file(QString::fromStdString(opts.source), true);
  }
  if (opts.range.has_value() && opts.range->valid()) {
    player_->seek_to_ms(opts.range->start_ms, true);
  }
  set_status("Loaded job configuration into Extract controls.");
}

void ExtractScreenWidget::on_view_job_frames(const QString& job_id) {
  if (!api_ || job_id.isEmpty()) return;
  QPointer<ExtractScreenWidget> self(this);
  api_->get_json("/extract/runs/" + job_id + "/frames", [self, job_id](const ApiResponse& resp) {
    if (!self) return;
    if (!resp.ok) {
      self->set_status("Failed to load run frames: " + resp.error);
      return;
    }
    json_util::JsonValue parsed;
    if (json_util::json_parse(resp.raw_body.toStdString(), parsed)) {
      const auto items = extract::parse_run_frames_response(parsed);
      self->gallery_panel_->set_items(items, job_id.toStdString());
      self->set_status(QString("Loaded %1 frame(s) from run %2.")
                           .arg(items.size())
                           .arg(job_id.left(8)));
    }
  });
}

void ExtractScreenWidget::on_load_recent_config(const extract::LoadedRecentConfig& cfg) {
  on_load_job_config(cfg.options);
  if (cfg.seek_to_ms.has_value()) {
    player_->seek_to_ms(*cfg.seek_to_ms, true);
  }
}

void ExtractScreenWidget::on_add_recent_to_queue(const extract::RecentEntry& entry) {
  extract::HoldKind kind = extract::HoldKind::Extract;
  if (entry.kind == extract::RecentRunKind::Gif) kind = extract::HoldKind::ExportGif;
  else if (entry.kind == extract::RecentRunKind::Mp4) kind = extract::HoldKind::ExportMp4;
  queue_panel_->add_hold_item(entry.options, kind, entry.video_duration_ms, current_iso_utc());
  set_status(QString("Added recent to queue (%1 on hold).")
                 .arg(queue_panel_->model().hold_items().size()));
}

void ExtractScreenWidget::on_delete_paths_requested(const QString& json_payload) {
  if (!api_) return;
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/extract/delete", parse_qjson_object(json_payload),
                  [self](const ApiResponse& resp) {
                    if (!self) return;
                    if (!resp.ok) {
                      self->set_status("Delete failed: " + resp.error);
                      return;
                    }
                    self->gallery_panel_->apply_delete_response_json(resp.raw_body.toStdString());
                  });
}

void ExtractScreenWidget::on_hover_thumbnail_requested(qint64 ts_ms, int width) {
  if (!api_ || active_is_folder_) return;
  const QString src = player_->active_video_path();
  if (src.isEmpty()) return;
  QJsonObject payload;
  payload["source"] = src;
  payload["t_ms"] = static_cast<qint64>(ts_ms);
  payload["width"] = std::clamp(width, 16, 3840);
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/extract/still", payload, [self, ts_ms](const ApiResponse& resp) {
    if (!self || !resp.ok) return;
    const QString img_path = resp.json.object().value("path").toString();
    if (!img_path.isEmpty()) {
      QImage img(img_path);
      if (!img.isNull()) self->player_->set_hover_thumbnail(ts_ms, img);
    }
  });
}

void ExtractScreenWidget::poll_server_jobs() {
  if (!api_) return;
  if (status_strip_ && status_strip_->state() == rp::dashboard::common::ScreenStatusStrip::State::Error)
    status_strip_->clear();
  QPointer<ExtractScreenWidget> self(this);
  api_->get_json("/jobs/pipeline", [self](const ApiResponse& resp) {
    if (!self) return;
    if (!resp.ok) {
      if (self->status_strip_ && self->status_strip_->state() !=
              rp::dashboard::common::ScreenStatusStrip::State::Error) {
        self->status_strip_->set_error(resp.error.isEmpty()
                                           ? QStringLiteral("Cannot reach the control server")
                                           : resp.error);
      }
      return;
    }
    if (self->status_strip_ && self->status_strip_->state() ==
                                   rp::dashboard::common::ScreenStatusStrip::State::Error) {
      self->status_strip_->clear();
    }
    const double now_s = static_cast<double>(std::time(nullptr));
    self->queue_panel_->sync_server_jobs_json(resp.raw_body.toStdString(), now_s);

    if (!self->active_run_id_.empty()) {
      if (auto job = self->queue_panel_->model().find_job(self->active_run_id_);
          job.has_value() && job->is_terminal()) {
        const std::string run = self->active_run_id_;
        self->active_run_id_.clear();
        if (job->state == "succeeded") {
          self->set_run_status(
              job->reused ? QStringLiteral("Already extracted with these settings: showing the existing frames")
                          : "Extract finished: " + QString::fromStdString(run).left(8));
          // Add the run's frames to the gallery; earlier output stays.
          self->append_run_frames(QString::fromStdString(run));
        } else {
          const QString err = QString::fromStdString(job->error.empty() ? job->state : job->error);
          self->set_run_status("Extract " + err);
          self->set_status("Extract job ended: " + err);
        }
      }
    }

    if (!self->active_export_id_.empty()) {
      if (auto job = self->queue_panel_->model().find_job(self->active_export_id_);
          job.has_value() && job->is_terminal()) {
        const std::string eid = self->active_export_id_;
        self->active_export_id_.clear();
        if (job->state == "succeeded") {
          self->last_export_output_path_ = job->result_output_path;
          const QString out = QString::fromStdString(job->result_output_path);
          self->set_run_status(
              out.isEmpty() ? "Export finished." : "Export saved: " + out);
          self->set_status(out.isEmpty() ? "Export finished." : "Export saved: " + out);
        } else {
          const QString err = QString::fromStdString(job->error.empty() ? job->state : job->error);
          self->set_run_status("Export " + err);
          self->set_status("Export job " + QString::fromStdString(eid).left(8) + " ended: " + err);
        }
      }
    }

    self->update_run_progress();
    if (self->queue_panel_->model().active_jobs().empty() && self->active_run_id_.empty() &&
        self->active_export_id_.empty()) {
      self->job_poll_timer_->stop();
    }
  });
}

std::string ExtractScreenWidget::current_iso_utc() {
  return QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
}

void ExtractScreenWidget::reset_layout_state() {
  if (gallery_splitter_) {
    gallery_splitter_->setSizes({280, 560});
    common::LayoutStore::save_splitter("extract", "gallery", gallery_splitter_);
  }
  if (splitter_) {
    splitter_->setSizes({680, 480});
    common::LayoutStore::save_splitter("extract", "main", splitter_);
  }
  if (folder_media_grid_) {
    folder_media_grid_->set_filter_text(QString());
    folder_media_grid_->set_extracted_only(false);
    folder_media_grid_->set_thumbnail_width(120);
  }
}

void ExtractScreenWidget::set_status(const QString& msg) {
  emit status_message(msg);
}

// ---------------------------------------------------------------------------
// ExtractScreen (rp::dashboard::Screen adapter)
// ---------------------------------------------------------------------------

ExtractScreen::ExtractScreen(QWidget* parent) : widget_(new ExtractScreenWidget(parent)) {}

ExtractScreen::~ExtractScreen() {
  delete widget_.data();
}

ScreenDescriptor ExtractScreen::descriptor() const {
  return {"extract", "Extract", "Dataset & Models",
          "Native libmpv video/folder extraction, frame step, range, snapshots, export, and gallery"};
}

void ExtractScreen::attach(const ScreenContext& ctx) {
  ctx_ = ctx;
  if (!widget_) widget_ = new ExtractScreenWidget();
  widget_->set_data_root(ctx_.data_root);
  widget_->set_api_client(ctx_.api);

  QObject::connect(widget_.data(), &ExtractScreenWidget::send_to_stitch_requested, widget_.data(),
                   [this](const QString& inputs_param) {
                     if (ctx_.navigate) {
                       ctx_.navigate(
                           NavigationRequest{"stitch", {{"inputs", inputs_param.toStdString()}}});
                     }
                   });
  QObject::connect(widget_.data(), &ExtractScreenWidget::compare_in_inspect_requested,
                   widget_.data(), [this](const QString& path_a, const QString& path_b) {
                     if (ctx_.navigate) {
                       ctx_.navigate(NavigationRequest{
                           "inspect",
                           {{"a", path_a.toStdString()}, {"b", path_b.toStdString()}}});
                     }
                   });
  QObject::connect(widget_.data(), &ExtractScreenWidget::status_message, widget_.data(),
                   [this](const QString& msg) {
                     if (ctx_.set_status) ctx_.set_status(msg.toStdString());
                   });
  QObject::connect(widget_.data(), &ExtractScreenWidget::session_dirty, widget_.data(),
                   [this]() { persist_session(); });

  load_persisted_session_once();
}

void ExtractScreen::on_activated(const NavigationRequest& request) {
  if (!widget_) return;
  load_persisted_session_once();

  // Never wipe existing open video or tabs when switching back to Extract;
  // only open a new source when explicitly requested via deep-link params.
  for (const char* key : {"video", "source", "path"}) {
    const auto it = request.params.find(key);
    if (it != request.params.end() && !it->second.empty()) {
      widget_->open_video_file(QString::fromStdString(it->second), true);
      return;
    }
  }
  const auto fit = request.params.find("folder");
  if (fit != request.params.end() && !fit->second.empty()) {
    widget_->open_episode_folder(QString::fromStdString(fit->second));
  }
}

void ExtractScreen::on_deactivated() {
  if (!widget_) return;
  // Pause playback gently while keeping the loaded video, tabs, range, cuts,
  // options, queue, recents, and gallery intact across screen switches.
  widget_->player()->pause_playback();
  persist_session();
}

bool ExtractScreen::can_close() {
  persist_session();
  return true;
}

std::vector<ScreenCommand> ExtractScreen::commands() {
  std::vector<ScreenCommand> cmds;
  if (!widget_) return cmds;
  QPointer<ExtractScreenWidget> w = widget_;
  cmds.push_back({"extract.load_output_folder", "Load Output Folder (Gallery)", "Extract", "",
                  "load folder gallery frames output directory",
                  [w]() { if (w) w->load_default_output_folder_gallery(); }});
  cmds.push_back({"extract.open_video", "Open Video File…", "Extract", "",
                  "browse open video mp4 mkv",
                  [w]() { if (w) w->browse_video_dialog(); }});
  cmds.push_back({"extract.open_folder", "Open Episode Folder…", "Extract", "",
                  "browse open folder directory episodes",
                  [w]() { if (w) w->browse_folder_dialog(); }});
  cmds.push_back({"extract.probe", "Probe Active Source", "Extract", "",
                  "ffprobe metadata fps resolution duration",
                  [w]() { if (w) w->probe_active_source(); }});
  cmds.push_back({"extract.toggle_play", "Play / Pause Video", "Extract", "Space",
                  "play pause playback toggle video",
                  [w]() { if (w && w->player()) w->player()->toggle_play(); }});
  cmds.push_back({"extract.snapshot", "Snapshot Current Frame", "Extract", "S",
                  "capture frame png still screenshot",
                  [w]() { if (w) w->submit_snapshot_now(); }});
  cmds.push_back({"extract.snapshot_picker", "Pick Snapshot Frame…", "Extract", "",
                  "frame picker still capture",
                  [w]() { if (w) w->open_snapshot_frame_picker(); }});
  cmds.push_back({"extract.clear_range", "Clear Extraction Range", "Extract", "",
                  "reset range start end in out",
                  [w]() { if (w && w->player()) w->player()->clear_range(); }});
  cmds.push_back({"extract.compare_gallery", "Compare Selected Gallery Frames", "Extract", "C",
                  "inspect compare diff two frames gallery",
                  [w]() { if (w && w->gallery_panel()) w->gallery_panel()->trigger_compare_selected(); }});
  cmds.push_back({"extract.poll_jobs", "Poll Extract Jobs", "Extract", "",
                  "refresh queue jobs status",
                  [w]() { if (w) w->poll_server_jobs(); }});
  return cmds;
}

std::vector<ShortcutHint> ExtractScreen::shortcuts() const {
  return {
      {"Space", "Play / Pause video", "Player"},
      {"← / →", "Skip backward / forward (Alt for 10×; Shift steps one frame)", "Player"},
      {", / .", "Step backward / forward one frame", "Player"},
      {"[ / ]", "Set extraction range Start / End at playhead", "Player"},
      {"Home / End", "Jump to extraction Start / End", "Player"},
      {"A / B", "Set playback-loop in / out (times show on Loop A / Loop B)", "Player"},
      {"L", "Toggle playback loop", "Player"},
      {"Shift+A or Shift+L", "Clear playback loop", "Player"},
      {"S", "Snapshot current frame", "Player"},
      {"Enter", "Start extracting current range (player focused)", "Player"},
      {"M", "Mute / unmute audio", "Player"},
      {"F", "Toggle fullscreen player (Esc exits)", "Player"},
      {"- / + / 0", "Decrease / increase / reset playback speed", "Player"},
      {"T", "Add tag at playhead", "Player"},
      {"C", "Add cut from extraction range (player) / Compare 2 gallery frames", "Player + Gallery"},
      {"Ctrl+W", "Close active video tab", "Player"},
      {"F2", "Rename selected gallery frame", "Gallery"},
      {"Ctrl+E", "Export selected gallery paths list", "Gallery"},
      {"Ctrl+Shift+C", "Copy selected gallery paths to clipboard", "Gallery"},
      {"Del", "Delete selected gallery items", "Gallery"},
      {"Enter / Space", "Open selected gallery frame in the preview window", "Gallery"},
      {"Esc", "Exit preview fullscreen, then close the preview window", "Preview"},
      {"F / F11", "Toggle preview-window fullscreen", "Preview"},
  };
}

void ExtractScreen::open_video(const QString& path, bool start_paused) {
  if (widget_) widget_->open_video_file(path, start_paused);
}

void ExtractScreen::open_folder(const QString& dir_path) {
  if (widget_) widget_->open_episode_folder(dir_path);
}

void ExtractScreen::open_dropped_paths(const QStringList& local_paths) {
  if (widget_) widget_->open_dropped_paths(local_paths);
}

void ExtractScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout_state();
}

void ExtractScreen::persist_session() {
  if (!widget_ || !ctx_.settings) return;
  ctx_.settings->set_string(kSettingsSessionKey, widget_->capture_session().serialize());
  if (!widget_->last_browse_dir().isEmpty()) {
    ctx_.settings->set_string(kSettingsLastBrowseDirKey, widget_->last_browse_dir().toStdString());
  }
  ctx_.settings->save();
}

void ExtractScreen::load_persisted_session_once() {
  if (session_loaded_ || !widget_ || !ctx_.settings) return;
  session_loaded_ = true;
  const std::string last_dir = ctx_.settings->get_string(kSettingsLastBrowseDirKey, "");
  if (!last_dir.empty()) {
    widget_->set_last_browse_dir(QString::fromStdString(last_dir));
  }
  const std::string raw = ctx_.settings->get_string(kSettingsSessionKey, "");
  if (raw.empty()) return;
  extract::ExtractScreenSession restored;
  if (extract::ExtractScreenSession::deserialize(raw, restored)) {
    widget_->restore_session(restored);
  }
}

}  // namespace rp::dashboard
