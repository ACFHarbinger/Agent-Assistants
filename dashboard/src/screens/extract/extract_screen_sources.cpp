// Which of the two things on the Extract screen is the extraction source: the video open in the
// player, or the folder listed in Available Media. An open video wins, so loading a folder does
// not disable Snapshot Frame, MP4 and GIF; the folder keeps its own Extract Folder action.

#include <utility>

#include "extract_screen_detail.hpp"

namespace rp::dashboard {
using namespace detail_extract_screen;

QString ExtractScreenWidget::open_video_source() const {
  const QString path = player_->active_video_path();
  std::error_code ec;
  if (path.isEmpty() || !std::filesystem::is_regular_file(path.toStdString(), ec) || ec) return {};
  return path;
}

void ExtractScreenWidget::open_episode_folder(const QString& folder_path, bool take_source) {
  const QString clean = folder_path.trimmed();
  if (clean.isEmpty()) return;
  active_folder_path_ = clean.toStdString();
  last_browse_dir_ = clean;
  const QString video = open_video_source();
  active_is_folder_ = take_source || video.isEmpty();
  if (active_is_folder_) {
    source_edit_->setText(clean);
    options_panel_->set_source_path(active_folder_path_, true);
  } else {
    source_edit_->setText(video);
  }
  export_panel_->set_options(options_panel_->options());
  scan_folder_media(clean);
  refresh_action_strip();
  const int n_videos = folder_media_grid_->video_count();
  const QString count = QString("%1 video%2").arg(n_videos).arg(n_videos == 1 ? "" : "s");
  if (active_is_folder_) {
    probe_label_->setText(count + " (folder)");
    if (api_ && !restoring_session_ && n_videos > 0 && n_videos <= 32) on_probe_clicked();
    set_status("Selected episode folder: " + clean);
  } else {
    set_status(QString("Loaded %1 (%2). The open video stays selected; Extract Folder runs them all.")
                   .arg(clean, count));
  }
  if (!restoring_session_) emit session_dirty();
}

// A session stores the loaded folder separately from the open video. Older sessions stored a
// loaded folder as the source, with the open video only in the player's tabs.
void ExtractScreenWidget::apply_restored_source(const extract::ExtractScreenSession& session) {
  std::string folder = session.scanned_folder_path;
  if (folder.empty() && session.active_video_is_folder) folder = session.active_video_path;
  const QString video = session.active_video_is_folder ? open_video_source()
                                                       : QString::fromStdString(session.active_video_path);
  active_folder_path_ = folder;
  if (!folder.empty()) scan_folder_media(QString::fromStdString(folder));
  if (!video.isEmpty()) {
    active_is_folder_ = false;
    if (player_->active_video_path() != video) player_->open_video(video, true);
    source_edit_->setText(video);
    options_panel_->set_source_path(video.toStdString(), false);
    export_panel_->set_options(options_panel_->options());
    if (!session.active_video_is_folder) {
      export_panel_->set_video_duration_ms(session.active_duration_ms);
      export_panel_->set_current_time_ms(session.active_position_ms);
    }
  } else if (!folder.empty()) {
    active_is_folder_ = true;
    source_edit_->setText(QString::fromStdString(folder));
    options_panel_->set_source_path(folder, true);
    export_panel_->set_options(options_panel_->options());
  }
  refresh_action_strip();
}

// The range and the cuts belong to the open video, so a folder run takes neither.
extract::ExtractOptionsState ExtractScreenWidget::folder_run_options() const {
  auto opts = options_panel_->options();
  opts.source = active_folder_path_;
  opts.source_is_folder = true;
  opts.range.reset();
  opts.cuts_ms.clear();
  return opts;
}

void ExtractScreenWidget::extract_loaded_folder() {
  if (active_folder_path_.empty()) return;
  submit_extract_now(folder_run_options(), options_panel_->settings(), 0, false);
}

void ExtractScreenWidget::hold_loaded_folder() {
  if (active_folder_path_.empty()) return;
  queue_panel_->add_hold_item(folder_run_options(), extract::HoldKind::Extract, 0, current_iso_utc(),
                              options_panel_->settings());
  set_status(QString("Added Extract Folder to queue (%1 on hold).")
                 .arg(queue_panel_->model().hold_items().size()));
}

}  // namespace rp::dashboard
