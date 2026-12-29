#include "screens/extract/extract_screen.hpp"
#include "screens/extract/export/frame_picker_dialog.hpp"
#include "screens/extract/gallery/selection_handoff.hpp"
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
#include <QMessageBox>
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
  post_export_job(format, json_payload, nullptr);
}

void ExtractScreenWidget::post_export_job(const QString& format, const QString& json_payload,
                                         const extract::HoldItem* held) {
  const auto kind =
      (format == "gif") ? extract::RecentRunKind::Gif : extract::RecentRunKind::Mp4;
  recents_panel_->record_run(kind, held ? held->options : options_panel_->options(),
                             held ? held->settings : options_panel_->settings(),
                             current_iso_utc(), 0, held ? held->video_duration_ms : player_->duration_ms());
  const bool from_queue = held != nullptr;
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
  const bool folder = options_panel_->options().source_is_folder;
  queue_panel_->add_hold_item(folder ? folder_run_options() : options_panel_->options(), kind,
                              folder ? 0 : export_panel_->video_duration_ms(), current_iso_utc(),
                              options_panel_->settings());
  // The view stays where it is; the status line says the item was queued.
  const QString what = kind == extract::HoldKind::ExportGif   ? QString("GIF")
                       : kind == extract::HoldKind::ExportMp4 ? QString("MP4")
                                                              : QString("Extract");
  set_status(QString("Added %1 to queue (%2 on hold).")
                 .arg(what)
                 .arg(queue_panel_->model().hold_items().size()));
}

void ExtractScreenWidget::on_start_hold_item(const extract::HoldItem& item) {
  if (item.kind == extract::HoldKind::Extract) {
    submit_extract_now(item.options, item.settings, item.video_duration_ms, true);
  } else {
    const auto fmt = (item.kind == extract::HoldKind::ExportGif) ? extract::ExportFormat::Gif
                                                                 : extract::ExportFormat::Mp4;
    post_export_job(
        QString::fromStdString(extract::to_string(fmt)),
        QString::fromStdString(json_util::json_stringify(
            extract::build_export_job_payload(item.options, fmt, item.video_duration_ms, item.settings))),
        &item);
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
      QString status = QString("Loaded %1 frame(s) from run %2.")
                           .arg(items.size())
                           .arg(job_id.left(8));
      if (extract::listing_truncated(parsed)) status += QStringLiteral(" · list truncated");
      self->set_status(status);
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
  queue_panel_->add_hold_item(entry.options, kind, entry.video_duration_ms, current_iso_utc(),
                              options_panel_->settings());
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
    if (!self->player_ || !self->player_->scrub_bar()) return;
    if (static_cast<qint64>(self->player_->scrub_bar()->hover_ms()) != ts_ms) return;
    const QString img_path = resp.json.object().value("path").toString();
    if (!img_path.isEmpty()) {
      QImage img(img_path);
      if (!img.isNull()) self->player_->set_hover_thumbnail(ts_ms, img);
    }
  });
}

namespace {

// A job's error is the tail of a Python traceback; its last line is the part worth showing.
QString describe_ended_job(const QString& what, const extract::ServerJobEntry& job) {
  if (job.state == "cancelled") return what + " cancelled";
  if (job.state == "interrupted") return what + " interrupted: the server restarted while it was running";
  const QStringList lines = QString::fromStdString(job.error).split('\n', Qt::SkipEmptyParts);
  return what + " failed: " + (lines.isEmpty() ? QString::fromStdString(job.state) : lines.last().trimmed());
}

}  // namespace

void ExtractScreenWidget::poll_server_jobs() {
  if (!api_) return;
  if (status_strip_ && status_strip_->state() == rp::dashboard::common::ScreenStatusStrip::State::Error)
    status_strip_->clear();
  QPointer<ExtractScreenWidget> self(this);
  // Polled every second, so ask for results without their per-frame lists.
  api_->get_json("/jobs/pipeline?summary=1", [self](const ApiResponse& resp) {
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
    self->apply_jobs_response(resp.raw_body.toStdString());
  });
}

void ExtractScreenWidget::track_extract_job(const QString& job_id) {
  if (job_id.isEmpty()) return;
  const std::string id = job_id.toStdString();
  if (std::find(active_run_ids_.begin(), active_run_ids_.end(), id) == active_run_ids_.end()) {
    active_run_ids_.push_back(id);
  }
  last_extract_job_id_ = id;
  running_text_.clear();
  update_run_progress();
}

void ExtractScreenWidget::apply_jobs_response(const std::string& raw_body) {
  queue_panel_->sync_server_jobs_json(raw_body, static_cast<double>(std::time(nullptr)));
  const auto& model = queue_panel_->model();

  QString ended;
  std::vector<std::string> finished_runs;
  std::vector<std::string> still_active;
  for (const std::string& id : active_run_ids_) {
    const auto job = model.find_job(id);
    if (!job || !job->is_terminal()) {
      still_active.push_back(id);
      continue;
    }
    if (job->state == "succeeded") {
      ended = job->reused
                  ? QStringLiteral("Already extracted with these settings: showing the existing frames")
                  : "Extract finished: " + QString::fromStdString(id).left(8);
      finished_runs.push_back(id);
    } else {
      ended = describe_ended_job(QStringLiteral("Extract"), *job);
    }
    set_status(ended);
  }
  active_run_ids_.swap(still_active);
  // Add each run's frames to the gallery; earlier output stays.
  for (const std::string& id : finished_runs) {
    if (!pending_stitch_run_id_.empty() && id == pending_stitch_run_id_) {
      const std::string shot = pending_stitch_shot_id_;
      pending_stitch_run_id_.clear();
      pending_stitch_shot_id_.clear();
      if (api_) {
        QPointer<ExtractScreenWidget> self(this);
        api_->get_json("/extract/runs/" + QString::fromStdString(id) + "/frames",
                       [self, id, shot](const ApiResponse& resp) {
                         if (!self || !resp.ok) return;
                         json_util::JsonValue parsed;
                         if (!json_util::json_parse(resp.raw_body.toStdString(), parsed)) return;
                         const auto items = extract::parse_run_frames_response(parsed);
                         self->gallery_panel_->append_items(items);
                         const std::string manifest =
                             extract::build_selection_manifest_for_gallery(id, items, shot);
                         if (!manifest.empty()) {
                           emit self->send_stitch_manifest_requested(QString::fromStdString(manifest));
                         }
                       });
      }
      continue;
    }
    append_run_frames(QString::fromStdString(id));
  }

  if (active_run_ids_.empty()) {
    running_text_.clear();
    if (!ended.isEmpty()) set_run_status(ended);
  } else {
    const auto job = followed_extract_job();
    QString text;
    if (!job) {
      text = QStringLiteral("Extract queued");
    } else if (job->state == "queued") {
      text = QStringLiteral("Extract: waiting for a free slot");
    } else if (job->state == "cancelling") {
      text = QStringLiteral("Extract: cancelling...");
    } else {
      text = "Extracting: " + (job->status_text.empty() ? QStringLiteral("starting...")
                                                         : QString::fromStdString(job->status_text));
    }
    if (active_run_ids_.size() > 1) text += QString(" (+%1 more)").arg(active_run_ids_.size() - 1);
    if (text != running_text_) {
      running_text_ = text;
      set_run_status(text);
    }
  }

  if (!active_export_id_.empty()) {
    if (auto job = model.find_job(active_export_id_); job.has_value() && job->is_terminal()) {
      active_export_id_.clear();
      QString text;
      if (job->state == "succeeded") {
        last_export_output_path_ = job->result_output_path;
        const QString out = QString::fromStdString(job->result_output_path);
        text = out.isEmpty() ? QStringLiteral("Export finished.") : "Export saved: " + out;
      } else {
        text = describe_ended_job(QStringLiteral("Export"), *job);
      }
      set_run_status(text);
      set_status(text);
    }
  }

  update_run_progress();
  const bool idle = model.active_jobs().empty() && active_run_ids_.empty() && active_export_id_.empty();
  if (idle) {
    job_poll_timer_->stop();
  } else if (api_ && !job_poll_timer_->isActive()) {
    job_poll_timer_->start();
  }
}

int ExtractScreenWidget::running_extract_count() const {
  int running = 0;
  for (const auto& job : queue_panel_->model().active_jobs()) {
    if (job.state == "running") ++running;
  }
  return running;
}

bool ExtractScreenWidget::confirm_close() {
  const int running = running_extract_count();
  if (running == 0) return true;
  if (close_prompt_) return close_prompt_(running);
  QMessageBox box(QMessageBox::Warning, QStringLiteral("Extraction running"),
                  running == 1 ? QStringLiteral("An extraction is still running.")
                               : QString("%1 extractions are still running.").arg(running),
                  QMessageBox::NoButton, window());
  box.setInformativeText(QStringLiteral(
      "Closing the app stops its server, which cancels them. Frames already written stay on "
      "disk, but they won't be added to the catalog."));
  auto* keep = box.addButton(QStringLiteral("Keep open"), QMessageBox::RejectRole);
  auto* quit = box.addButton(QStringLiteral("Close and cancel"), QMessageBox::DestructiveRole);
  box.setDefaultButton(keep);
  box.setEscapeButton(keep);
  box.exec();
  return box.clickedButton() == quit;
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
  unsubscribe_settings();
  delete widget_.data();
}

ScreenDescriptor ExtractScreen::descriptor() const {
  return {"extract", "Extract", "Dataset & Models",
          "Native libmpv video/folder extraction, frame step, range, snapshots, export, and gallery"};
}

void ExtractScreen::attach(const ScreenContext& ctx) {
  unsubscribe_settings();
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
  QObject::connect(widget_.data(), &ExtractScreenWidget::send_stitch_manifest_requested, widget_.data(),
                   [this](const QString& manifest_json) {
                     if (ctx_.navigate) {
                       ctx_.navigate(NavigationRequest{
                           "stitch",
                           {{"manifest_json", manifest_json.toStdString()}, {"mode", "panorama"}}});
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
  if (widget_->player()) {
    QObject::connect(widget_->player(), &extract::ExtractPlayerWidget::wheel_seek_step_changed,
                     widget_.data(), [this](qint64 ms) {
                       if (syncing_wheel_pref_) return;
                       if (ctx_.settings) {
                         syncing_wheel_pref_ = true;
                         ctx_.settings->set_int("ui.extract_wheel_seek_ms", static_cast<int>(ms));
                         ctx_.settings->save();
                         syncing_wheel_pref_ = false;
                       }
                       persist_session();
                     });
  }

  load_persisted_session_once();
  if (ctx_.settings) {
    if (!ctx_.settings->contains("ui.extract_wheel_seek_ms") && widget_->player() &&
        widget_->player()->wheel_seek_ms() != extract::kDefaultWheelSeekMs) {
      ctx_.settings->set_int("ui.extract_wheel_seek_ms",
                             static_cast<int>(widget_->player()->wheel_seek_ms()));
      ctx_.settings->save();
    }
    apply_wheel_seek_preference();
    settings_sub_ = ctx_.settings->subscribe(
        [this](const std::string& key, const std::string&) {
          if (key == "ui.extract_wheel_seek_ms") apply_wheel_seek_preference();
        });
    account_sub_ = ctx_.settings->subscribe_account(
        [this](const std::string&) { apply_wheel_seek_preference(); });
  }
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
  return !widget_ || widget_->confirm_close();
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
      {"K", "Keep the focused or selected gallery frames", "Gallery triage"},
      {"H", "Hide the focused or selected gallery frames (recoverable)", "Gallery triage"},
      {"U", "Mark the focused or selected gallery frames Uncertain", "Gallery triage"},
      {"B", "Mark Bridge: registration only, no composite pixels", "Gallery triage"},
      {"Z / Ctrl+Z", "Undo the last gallery triage action (20 steps)", "Gallery triage"},
      {"[ / ]", "Move to the previous / next gallery shot", "Gallery triage"},
      {"Shift+H", "Show or hide hidden gallery rows", "Gallery triage"},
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

std::string ExtractScreen::save_session_state() const {
  if (!widget_) return {};
  return widget_->capture_session().serialize();
}

void ExtractScreen::restore_session_state(const std::string& state) {
  if (!widget_ || state.empty()) return;
  extract::ExtractScreenSession restored;
  if (extract::ExtractScreenSession::deserialize(state, restored)) {
    session_loaded_ = true;
    widget_->restore_session(restored);
    if (ctx_.settings && ctx_.settings->contains("ui.extract_wheel_seek_ms")) {
      apply_wheel_seek_preference();
    }
  }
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
  if (!ctx_.allow_session_restore) {
    if (ctx_.settings->contains("ui.extract_wheel_seek_ms")) {
      apply_wheel_seek_preference();
    }
    return;
  }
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
  if (ctx_.settings && ctx_.settings->contains("ui.extract_wheel_seek_ms")) {
    apply_wheel_seek_preference();
  }
}

void ExtractScreen::apply_wheel_seek_preference() {
  if (!widget_ || !widget_->player() || !ctx_.settings || syncing_wheel_pref_) return;
  syncing_wheel_pref_ = true;
  const int ms = ctx_.settings->get_int("ui.extract_wheel_seek_ms",
                                        static_cast<int>(extract::kDefaultWheelSeekMs));
  widget_->player()->set_seek_step_ms(ms);
  syncing_wheel_pref_ = false;
}

void ExtractScreen::unsubscribe_settings() {
  if (ctx_.settings) {
    if (settings_sub_ != 0) ctx_.settings->unsubscribe(settings_sub_);
    if (account_sub_ != 0) ctx_.settings->unsubscribe(account_sub_);
  }
  settings_sub_ = 0;
  account_sub_ = 0;
}

}  // namespace rp::dashboard
