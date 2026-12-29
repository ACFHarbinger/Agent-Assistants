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


void ExtractScreenWidget::restore_session(const extract::ExtractScreenSession& session) {
  extract::ExtractScreenSession clean = session;
  clean.sanitize();

  restoring_session_ = true;
  options_panel_->set_settings(clean.settings);
  export_panel_->set_settings(clean.settings);
  gallery_panel_->set_thumbnail_size(clean.settings.thumb_size);
  player_->set_seek_step_ms(clean.settings.seek_step_ms);

  options_panel_->set_options(clean.options);
  export_panel_->set_options(clean.options);

  queue_panel_->model().load_state_json(clean.queue_state_json, clean.settings);
  queue_panel_->refresh_ui();

  recents_panel_->model().load_json(clean.recents_json, clean.settings.recents_limit);
  recents_panel_->refresh_ui();

  if (clean.image_cutter_json.is_object() && clean.image_cutter_json.find("frame_w")) {
    image_cutter_panel_->set_config(extract::ImageCutterConfig::from_json(clean.image_cutter_json));
  }

  sync_output_row();
  refresh_recents_combo();

  active_run_ids_.clear();
  if (!clean.active_run_id.empty()) active_run_ids_.push_back(clean.active_run_id);
  mode_tabs_->setCurrentIndex(clean.top_tab_index);
  // Sessions saved with the old five side tabs may hold an index past the three tabs now.
  side_tabs_->setCurrentIndex(std::clamp(clean.right_tab_index, 0, side_tabs_->count() - 1));
  const int total_w = std::max(1000, splitter_->width());
  const int left_w = static_cast<int>(total_w * clean.splitter_ratio);
  splitter_->setSizes({left_w, std::max(200, total_w - left_w)});

  if (!clean.player_session_json.empty()) {
    player_->restore_session_json(QString::fromStdString(clean.player_session_json));
  }

  apply_restored_source(clean);
  if (gallery_splitter_ && folder_media_grid_ && folder_media_grid_->isVisible()) {
    const int total_h =
        gallery_splitter_->height() > 0 ? gallery_splitter_->height() : 840;
    const int top_h = std::max(160, static_cast<int>(total_h * clean.gallery_splitter_ratio));
    gallery_splitter_->setSizes({top_h, std::max(360, total_h - top_h)});
  }
  restoring_session_ = false;
  load_startup_gallery();
}

QString ExtractScreenWidget::active_source_path() const {
  return active_is_folder_ ? QString::fromStdString(active_folder_path_)
                           : player_->active_video_path();
}

void ExtractScreenWidget::set_api_client(ApiClient* api) {
  api_ = api;
  if (api_) {
    poll_server_jobs();
    load_startup_gallery();
  }
}

void ExtractScreenWidget::set_data_root(std::string data_root) {
  data_root_ = std::move(data_root);
  if (image_cutter_panel_) {
    image_cutter_panel_->set_default_out_root(resolve_effective_extract_root());
  }
}

void ExtractScreenWidget::submit_snapshot_now() {
  const auto opts = options_panel_->options();
  if (opts.source.empty()) return;
  const int64_t snapped_ms =
      extract::snap_to_frame_ms(player_->current_position_ms(), player_->fps());
  const auto payload =
      extract::build_snapshot_payload(opts, snapped_ms, options_panel_->settings());
  on_snapshot_requested(QString::fromStdString(json_util::json_stringify(payload)));
}

void ExtractScreenWidget::open_snapshot_frame_picker() {
  const auto opts = options_panel_->options();
  if (opts.source.empty() || opts.source_is_folder) return;
  extract::FramePickerDialog dlg(QString::fromStdString(opts.source), player_->duration_ms(),
                                 player_->fps(), player_->current_position_ms(), this);
  if (dlg.exec() == QDialog::Accepted) {
    const int64_t picked_ms = dlg.selected_time_ms();
    player_->seek_to_ms(picked_ms, true);
    export_panel_->set_current_time_ms(picked_ms);
    const auto payload =
        extract::build_snapshot_payload(opts, picked_ms, options_panel_->settings());
    on_snapshot_requested(QString::fromStdString(json_util::json_stringify(payload)));
  }
}

void ExtractScreenWidget::submit_extract_now() {
  if (options_panel_->options().source_is_folder) {
    extract_loaded_folder();
    return;
  }
  submit_extract_now(options_panel_->options(), options_panel_->settings(),
                     export_panel_->video_duration_ms(), false);
}

void ExtractScreenWidget::submit_export_now(extract::ExportFormat format) {
  const auto opts = options_panel_->options();
  if (opts.source.empty()) return;
  const auto payload = extract::build_export_job_payload(
      opts, format, player_->duration_ms(), options_panel_->settings());
  on_export_job_requested(QString::fromStdString(extract::to_string(format)),
                          QString::fromStdString(json_util::json_stringify(payload)));
}

void ExtractScreenWidget::load_run_frames(const QString& job_id) {
  on_view_job_frames(job_id);
}

void ExtractScreenWidget::browse_video_dialog() { on_browse_video(); }

void ExtractScreenWidget::browse_folder_dialog() { on_browse_folder(); }

void ExtractScreenWidget::load_default_output_folder_gallery() {
  const auto opts = options_panel_->options();
  const std::string chosen =
      !opts.out_dir.empty()
          ? opts.out_dir
          : (!options_panel_->settings().default_out_dir.empty()
                 ? options_panel_->settings().default_out_dir
                 : resolve_effective_extract_root());
  load_output_folder_gallery(QString::fromStdString(chosen));
}

void ExtractScreenWidget::load_output_folder_gallery(const QString& dir_path) {
  const QString clean = dir_path.trimmed();
  if (clean.isEmpty()) return;
  if (!api_) {
    set_status("Control API not connected — cannot load output folder.");
    return;
  }
  const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(clean));
  const int generation = property("outputFolderLoadGeneration").toInt() + 1;
  setProperty("outputFolderLoadGeneration", generation);
  QPointer<ExtractScreenWidget> self(this);
  api_->get_json("/extract/outputs?dir=" + encoded, [self, clean, generation](const ApiResponse& resp) {
    if (!self) return;
    if (self->property("outputFolderLoadGeneration").toInt() != generation) return;
    if (!resp.ok) {
      self->set_status("Failed to load output folder: " + resp.error);
      return;
    }
    json_util::JsonValue parsed;
    if (json_util::json_parse(resp.raw_body.toStdString(), parsed)) {
      const auto items = extract::parse_outputs_response(parsed);
      self->gallery_panel_->set_items(items, "");
      QString status = QString("Loaded %1 file(s) from %2.").arg(items.size()).arg(clean);
      if (extract::listing_truncated(parsed)) status += QStringLiteral(" · list truncated");
      self->set_status(status);
    }
  });
}

void ExtractScreenWidget::scan_folder_media(const QString& folder_path) {
  const auto opts = options_panel_->options();
  const std::string extract_root = resolve_effective_extract_root();
  const std::string out_root =
      !opts.out_dir.empty()
          ? opts.out_dir
          : (!options_panel_->settings().default_out_dir.empty()
                 ? options_panel_->settings().default_out_dir
                 : extract_root);
  const std::string thumb_cache = (std::filesystem::path(extract_root) / "_thumbs").string();
  folder_media_grid_->set_folder(folder_path.toStdString(), out_root, thumb_cache);
  fit_page_height();
  if (folder_media_grid_->isVisible() && gallery_splitter_) {
    const bool restored =
        common::LayoutStore::restore_splitter("extract", "media", gallery_splitter_);
    const auto sz = gallery_splitter_->sizes();
    if (!restored || sz.size() < 2 || sz[0] < 200) {
      // The real height: the output gallery pane below now takes part of the page.
      const int total = gallery_splitter_->height() > 0
                            ? gallery_splitter_->height() - gallery_splitter_->handleWidth()
                            : 840;
      const int top_h = std::max(200, static_cast<int>(total * 0.34));
      gallery_splitter_->setSizes({top_h, std::max(200, total - top_h)});
    }
  }
}

std::string ExtractScreenWidget::resolve_effective_extract_root() const {
  if (!data_root_.empty()) {
    return (std::filesystem::path(data_root_) / "extract").string();
  }
  if (const char* env_data = std::getenv("ROGUE_PLAY_DATA"); env_data && *env_data) {
    return (std::filesystem::path(env_data) / "extract").string();
  }
  if (const char* home = std::getenv("HOME"); home && *home) {
    return (std::filesystem::path(home) / "RoguePlay-Data" / "extract").string();
  }
  return "extract";
}

void ExtractScreenWidget::dragEnterEvent(QDragEnterEvent* event) {
  if (!event->mimeData()->hasUrls()) {
    event->ignore();
    return;
  }
  std::vector<std::string> paths;
  for (const auto& url : event->mimeData()->urls()) {
    if (url.isLocalFile()) paths.push_back(url.toLocalFile().toStdString());
  }
  if (extract::classify_dropped_paths(paths).has_usable_media()) {
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void ExtractScreenWidget::dropEvent(QDropEvent* event) {
  QStringList paths;
  for (const auto& url : event->mimeData()->urls()) {
    if (url.isLocalFile()) paths << url.toLocalFile();
  }
  if (!paths.isEmpty()) {
    open_dropped_paths(paths);
    event->acceptProposedAction();
  }
}

void ExtractScreenWidget::on_browse_video() {
  const QString start_dir =
      !last_browse_dir_.isEmpty() ? last_browse_dir_ : source_edit_->text();
  const QString file = QFileDialog::getOpenFileName(
      this, "Open Video for Extraction", start_dir,
      "Videos (*.mp4 *.mkv *.webm *.mov *.avi *.m4v *.ts *.ogv);;All Files (*)");
  if (!file.isEmpty()) {
    last_browse_dir_ = QString::fromStdString(
        std::filesystem::path(file.toStdString()).parent_path().string());
    open_video_file(file, true);
  }
}

void ExtractScreenWidget::on_browse_folder() {
  const QString start_dir =
      !last_browse_dir_.isEmpty() ? last_browse_dir_ : source_edit_->text();
  const QString dir =
      QFileDialog::getExistingDirectory(this, "Open Episode Folder", start_dir);
  if (!dir.isEmpty()) {
    last_browse_dir_ = dir;
    open_episode_folder(dir);
  }
}

void ExtractScreenWidget::on_load_path_clicked() {
  const QString raw = source_edit_->text().trimmed();
  if (raw.isEmpty()) return;
  std::error_code ec;
  if (std::filesystem::is_directory(std::filesystem::path(raw.toStdString()), ec) && !ec) {
    open_episode_folder(raw);
  } else {
    open_video_file(raw, true);
  }
}

void ExtractScreenWidget::on_probe_clicked() {
  const QString src = active_source_path();
  if (src.isEmpty()) return;
  if (!api_) {
    set_status("Control API not connected — cannot probe.");
    return;
  }
  QJsonObject payload;
  payload["source"] = src;
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/extract/probe", payload, [self](const ApiResponse& resp) {
    if (!self) return;
    if (!resp.ok) {
      self->set_status("Probe failed: " + resp.error);
      return;
    }
    const auto obj = resp.json.object();
    if (obj.contains("video_count")) {
      const int n = obj.value("video_count").toInt();
      const qint64 dur = static_cast<qint64>(obj.value("total_duration_ms").toDouble());
      self->probe_label_->setText(
          QString("%1 videos · %2")
              .arg(n)
              .arg(QString::fromStdString(
                  extract::format_time_ms(dur, extract::TimeDisplayFormat::MsMs))));
    } else {
      const int w = obj.value("width").toInt();
      const int h = obj.value("height").toInt();
      const double fps = obj.value("fps").toDouble();
      const qint64 dur = static_cast<qint64>(obj.value("duration_ms").toDouble());
      if (dur > 0) self->export_panel_->set_video_duration_ms(dur);
      self->probe_label_->setText(
          QString("%1×%2 · %3 fps · %4")
              .arg(w)
              .arg(h)
              .arg(fps, 0, 'f', 2)
              .arg(QString::fromStdString(
                  extract::format_time_ms(dur, extract::TimeDisplayFormat::MsMs))));
    }
    self->set_status("Probe complete.");
  });
}

void ExtractScreenWidget::on_player_video_changed(const QString& path) {
  if (path.isEmpty()) return;
  active_is_folder_ = false;
  source_edit_->setText(path);
  if (folder_media_grid_) {
    folder_media_grid_->set_active_video_path(path);
  }
  sync_open_video_tiles();
  options_panel_->set_source_path(path.toStdString(), false);
  export_panel_->set_options(options_panel_->options());
  sync_cuts_from_player();
  if (api_ && !restoring_session_) on_probe_clicked();
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::on_player_range_changed(qint64 start_ms,
                                                  qint64 end_ms,
                                                  bool valid,
                                                  qint64 /*effective_ms*/) {
  if (valid && end_ms > start_ms) {
    options_panel_->set_range(extract::TimeRangeMs{start_ms, end_ms});
  } else {
    options_panel_->set_range(std::nullopt);
  }
  export_panel_->set_options(options_panel_->options());
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::on_player_cuts_changed() {
  sync_cuts_from_player();
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::sync_cuts_from_player() {
  std::vector<extract::CutSegmentMs> cuts;
  if (const auto* tab = player_->session().active()) {
    for (const auto& c : tab->cuts) {
      if (c.end_ms > c.start_ms) cuts.push_back({c.start_ms, c.end_ms});
    }
  }
  options_panel_->set_cuts(cuts);
  export_panel_->set_options(options_panel_->options());
}

void ExtractScreenWidget::on_options_changed(const extract::ExtractOptionsState& opts) {
  export_panel_->set_options(opts);
  sync_output_row();
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::on_settings_applied(const extract::ExtractSettings& settings) {
  export_panel_->set_settings(settings);
  gallery_panel_->set_thumbnail_size(settings.thumb_size);
  recents_panel_->apply_recents_limit(settings.recents_limit);
  player_->set_seek_step_ms(settings.seek_step_ms);
  sync_output_row();
  set_status("Extract settings applied.");
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::on_snapshot_requested(const QString& json_payload) {
  const int64_t snap_t_ms =
      extract::snap_to_frame_ms(player_->current_position_ms(), player_->fps());
  recents_panel_->record_run(extract::RecentRunKind::Snapshot, options_panel_->options(),
                             options_panel_->settings(), current_iso_utc(),
                             snap_t_ms, player_->duration_ms());
  if (!api_) {
    set_run_status("Snapshot: control API not connected");
    return;
  }
  set_run_status("Snapshot: capturing...");
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/extract/snapshot", parse_qjson_object(json_payload),
                  [self, snap_t_ms](const ApiResponse& resp) {
                    if (!self) return;
                    if (!resp.ok) {
                      self->set_run_status("Snapshot failed: " + resp.error);
                      self->set_status("Snapshot failed: " + resp.error);
                      return;
                    }
                    const QString out = resp.json.object().value("output_path").toString();
                    self->last_snapshot_path_ = out.toStdString();
                    if (!out.isEmpty()) {
                      std::filesystem::path p(self->last_snapshot_path_);
                      std::error_code ec;
                      extract::GalleryItem item;
                      item.id = p.filename().string();
                      item.name = p.filename().string();
                      item.path = self->last_snapshot_path_;
                      item.kind = "image";
                      item.mode = "snapshot";
                      item.t_ms = snap_t_ms;
                      item.mtime = static_cast<double>(std::time(nullptr));
                      if (std::filesystem::exists(p, ec) && !ec) {
                        item.size_bytes = static_cast<int64_t>(std::filesystem::file_size(p, ec));
                      }
                      self->gallery_panel_->append_item(item);
                    }
                    self->set_run_status("Snapshot saved: " + out);
                    self->set_status("Snapshot saved: " + out);
                  });
}

void ExtractScreenWidget::trigger_stitch_this_pan() {
  const auto opts = options_panel_->options();
  pending_stitch_after_enqueue_ = true;
  if (opts.range.has_value() && opts.range->valid()) {
    pending_stitch_shot_id_ =
        "pan-" + std::to_string(opts.range->start_ms) + "-" + std::to_string(opts.range->end_ms);
  } else {
    pending_stitch_shot_id_ = "pan-full";
  }
  submit_extract_now(opts, options_panel_->settings(),
                     export_panel_->video_duration_ms(), false);
  if (pending_stitch_run_id_.empty() && !api_) pending_stitch_after_enqueue_ = false;
}

void ExtractScreenWidget::submit_extract_now(extract::ExtractOptionsState options,
                                              extract::ExtractSettings settings,
                                              int64_t duration_ms, bool from_queue) {
  const QString json_body = export_panel_->extract_with(options, duration_ms, settings);
  if (json_body.isEmpty()) {
    pending_stitch_after_enqueue_ = false;
    return;
  }
  const bool handoff_to_stitch = pending_stitch_after_enqueue_;
  pending_stitch_after_enqueue_ = false;
  recents_panel_->record_run(extract::RecentRunKind::Extract, options, settings,
                             current_iso_utc(), 0, duration_ms);
  if (!api_) {
    set_run_status("Extract: control API not connected");
    return;
  }
  set_run_status("Extract: queueing job...");
  QPointer<ExtractScreenWidget> self(this);
  api_->post_json("/jobs/pipeline", parse_qjson_object(json_body),
                  [self, from_queue, handoff_to_stitch](const ApiResponse& resp) {
                    if (!self) return;
                    if (!resp.ok) {
                      self->set_run_status("Extract enqueue failed: " + resp.error);
                      self->set_status("Extract enqueue failed: " + resp.error);
                      return;
                    }
                    const QString id = extract_job_id(resp.json.object());
                    if (from_queue) self->queue_panel_->note_dispatched_job(id.toStdString());
                    if (handoff_to_stitch) self->pending_stitch_run_id_ = id.toStdString();
                    self->track_extract_job(id);
                    self->set_run_status(QStringLiteral("Extract queued"));
                    self->set_status("Queued extract job " + id);
                    self->job_poll_timer_->start();
                    self->poll_server_jobs();
                  });
}

}  // namespace rp::dashboard
