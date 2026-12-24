#pragma once

#include <vector>

#include <functional>

#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <optional>
#include <string>

#include "core/screen.h"
#include "screens/extract/export/export_panel.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "screens/extract/extract_screen_session.hpp"
#include "screens/extract/folder/folder_media_grid.hpp"
#include "screens/extract/gallery/gallery_panel.hpp"
#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "screens/extract/options/options_panel.hpp"
#include "screens/extract/player/extract_player_widget.hpp"
#include "screens/extract/queue/queue_panel.hpp"
#include "screens/extract/recents/recents_panel.hpp"

class QAction;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QSplitter;
class QTabWidget;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace rp::dashboard {

class ApiClient;

// Unified native Extract screen widget (#227) merging #217's ExtractPlayerWidget
// (left: libmpv OpenGL, multi-video tabs, scrub bar, frame step, A/B, shortcuts)
// with #218's Options/Settings, Export, Queue, Recents, and Gallery/Lightbox
// panels, drag-and-drop file/folder open, Probe, live job polling, and full
// ExtractScreenSession persistence across screen switches & restarts.
//
// Layout, top to bottom (Image-Toolkit's Extract tab order):
//   source bar; Output folder row; Available Media (gallery_splitter_ top);
//   workspace (player + action strip | side tabs Extraction Settings / Queue /
//   Recents); output-folder Gallery (output_splitter_ bottom, loaded at start).
class ExtractScreenWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ExtractScreenWidget(QWidget* parent = nullptr);
  ~ExtractScreenWidget() override;

  extract::ExtractPlayerWidget* player() const { return player_; }
  extract::ExtractOptionsPanel* options_panel() const { return options_panel_; }
  extract::ExtractExportPanel* export_panel() const { return export_panel_; }
  extract::ExtractQueuePanel* queue_panel() const { return queue_panel_; }
  extract::ExtractRecentsPanel* recents_panel() const { return recents_panel_; }
  extract::ExtractGalleryPanel* gallery_panel() const { return gallery_panel_; }
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  extract::FolderMediaGridWidget* folder_media_grid() const { return folder_media_grid_; }
  extract::ImageCutterPanel* image_cutter_panel() const { return image_cutter_panel_; }
  QTabWidget* mode_tabs() const { return mode_tabs_; }
  QTabWidget* side_tabs() const { return side_tabs_; }
  QSplitter* gallery_splitter() const { return gallery_splitter_; }
  // Vertical: [Available Media + workspace] over the output-folder Gallery.
  QSplitter* output_splitter() const { return output_splitter_; }
  QLineEdit* output_dir_edit() const { return out_dir_edit_; }
  QComboBox* recents_combo() const { return recents_combo_; }
  QLabel* run_status_label() const { return run_status_label_; }
  QProgressBar* run_progress_bar() const { return run_progress_; }
  // Action strip under the player.
  QPushButton* strip_snapshot_button() const { return strip_snapshot_btn_; }
  QPushButton* strip_extract_button() const { return strip_extract_btn_; }
  QPushButton* strip_stitch_pan_button() const { return strip_stitch_pan_btn_; }
  QPushButton* strip_mp4_button() const { return strip_mp4_btn_; }
  QPushButton* strip_gif_button() const { return strip_gif_btn_; }
  QToolButton* strip_hold_button() const { return strip_hold_btn_; }
  QPushButton* strip_folder_button() const { return strip_folder_btn_; }
  QComboBox* strip_size_combo() const { return strip_size_combo_; }
  QSplitter* main_splitter() const { return splitter_; }
  QLabel* probe_label() const { return probe_label_; }
  void reset_layout_state();

  // Opens local video(s) or an episode folder directly. Never resets other tabs.
  void open_video_file(const QString& path, bool start_paused = true);
  // Lists the folder in Available Media. It becomes the extraction source when no video is
  // open, or when `take_source` is set (loading a saved folder configuration).
  void open_episode_folder(const QString& folder_path, bool take_source = false);
  void open_dropped_paths(const QStringList& local_paths);
  void probe_active_source();

  // Captures and restores the full shared session (selected video, tabs,
  // range, cuts, options, settings, queue hold, recents, right tab, splitter).
  extract::ExtractScreenSession capture_session() const;
  void restore_session(const extract::ExtractScreenSession& session);

  QString active_source_path() const;
  bool active_source_is_folder() const { return active_is_folder_; }

  void set_api_client(ApiClient* api);
  void set_data_root(std::string data_root);
  void set_last_browse_dir(const QString& dir) { last_browse_dir_ = dir; }
  QString last_browse_dir() const { return last_browse_dir_; }
  void poll_server_jobs();
  // One GET /jobs/pipeline body: reports on the jobs this screen follows.
  void apply_jobs_response(const std::string& raw_body);
  // Follows an extract job until it ends. Any number can be followed at once.
  void track_extract_job(const QString& job_id);
  // The control server cancels its running jobs when it stops, so closing the app asks first.
  int running_extract_count() const;
  bool confirm_close();
  void set_close_prompt(std::function<bool(int)> prompt) { close_prompt_ = std::move(prompt); }

  // Triggers the same code paths as clicking the corresponding UI actions.
  void submit_snapshot_now();
  void open_snapshot_frame_picker();
  void submit_extract_now();
  void trigger_stitch_this_pan();
  void submit_export_now(extract::ExportFormat format);
  void load_run_frames(const QString& job_id);
  void load_output_folder_gallery(const QString& dir_path);
  void browse_video_dialog();
  void browse_folder_dialog();
  void load_default_output_folder_gallery();
  QListWidget* folder_media_list() const {
    return folder_media_grid_ ? folder_media_grid_->list_widget() : nullptr;
  }

  std::string last_extract_job_id() const { return last_extract_job_id_; }
  std::string last_export_job_id() const { return last_export_job_id_; }
  std::string last_snapshot_path() const { return last_snapshot_path_; }
  std::string last_export_output_path() const { return last_export_output_path_; }

 signals:
  void send_to_stitch_requested(const QString& inputs_param);
  void send_stitch_manifest_requested(const QString& manifest_json);
  void compare_in_inspect_requested(const QString& path_a, const QString& path_b);
  void status_message(const QString& msg);
  void session_dirty();

 protected:
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private slots:
  void on_browse_video();
  void on_browse_folder();
  void on_load_path_clicked();
  void on_probe_clicked();
  void on_player_video_changed(const QString& path);
  void on_player_range_changed(qint64 start_ms, qint64 end_ms, bool valid, qint64 effective_ms);
  void on_player_cuts_changed();
  void on_options_changed(const rp::dashboard::extract::ExtractOptionsState& opts);
  void on_settings_applied(const rp::dashboard::extract::ExtractSettings& settings);
  void on_snapshot_requested(const QString& json_payload);
  void on_export_job_requested(const QString& format, const QString& json_payload);
  void on_hold_current_requested(rp::dashboard::extract::HoldKind kind);
  void on_start_hold_item(const rp::dashboard::extract::HoldItem& item);
  void on_cancel_server_job(const QString& job_id);
  void on_load_job_config(const rp::dashboard::extract::ExtractOptionsState& opts);
  void on_view_job_frames(const QString& job_id);
  void on_load_recent_config(const rp::dashboard::extract::LoadedRecentConfig& cfg);
  void on_add_recent_to_queue(const rp::dashboard::extract::RecentEntry& entry);
  void on_delete_paths_requested(const QString& json_payload);
  void on_hover_thumbnail_requested(qint64 ts_ms, int width);

 private:
  void build_ui();
  void submit_extract_now(extract::ExtractOptionsState options, extract::ExtractSettings settings,
                          int64_t duration_ms, bool from_queue);
  void post_export_job(const QString& format, const QString& json_payload, const extract::HoldItem* held);
  void wire_signals();
  // Layout pieces and their wiring (extract_screen_layout.cpp).
  void build_output_row(QWidget* page, QVBoxLayout* root);
  QWidget* build_player_column(QWidget* parent);
  QWidget* build_action_strip(QWidget* page);
  // Source selection between the open video and the loaded folder (extract_screen_sources.cpp).
  QString open_video_source() const;
  void apply_restored_source(const extract::ExtractScreenSession& session);
  extract::ExtractOptionsState folder_run_options() const;
  void extract_loaded_folder();
  void hold_loaded_folder();
  QWidget* build_settings_page(QWidget* parent);
  void wire_layout_signals();
  void apply_out_dir(const QString& dir);
  void open_out_dir(const QString& dir);
  void commit_output_row();
  void sync_output_row();
  void refresh_action_strip();
  void refresh_recents_combo();
  void set_run_status(const QString& text);
  void update_run_progress();
  // The followed extraction the bar and status text describe: a running one first.
  std::optional<extract::ServerJobEntry> followed_extract_job() const;
  void append_run_frames(const QString& job_id);
  void load_startup_gallery();
  void sync_open_video_tiles();
  void fit_page_height();
  void scan_folder_media(const QString& folder_path);
  std::string resolve_effective_extract_root() const;
  static std::string current_iso_utc();
  void sync_cuts_from_player();
  void set_status(const QString& msg);

  QTabWidget* mode_tabs_ = nullptr;
  QSplitter* gallery_splitter_ = nullptr;
  QSplitter* output_splitter_ = nullptr;
  QSplitter* splitter_ = nullptr;
  QLineEdit* out_dir_edit_ = nullptr;
  QPushButton* strip_snapshot_btn_ = nullptr;
  QPushButton* strip_extract_btn_ = nullptr;
  QPushButton* strip_stitch_pan_btn_ = nullptr;
  QPushButton* strip_mp4_btn_ = nullptr;
  QPushButton* strip_gif_btn_ = nullptr;
  QToolButton* strip_hold_btn_ = nullptr;
  QPushButton* strip_folder_btn_ = nullptr;
  QAction* hold_folder_act_ = nullptr;
  QComboBox* strip_size_combo_ = nullptr;
  QWidget* page_content_ = nullptr;
  QLabel* run_status_label_ = nullptr;
  QProgressBar* run_progress_ = nullptr;
  QComboBox* recents_combo_ = nullptr;
  QSpinBox* recents_n_spin_ = nullptr;
  QLineEdit* source_edit_ = nullptr;
  QLabel* probe_label_ = nullptr;
  extract::FolderMediaGridWidget* folder_media_grid_ = nullptr;
  extract::ExtractPlayerWidget* player_ = nullptr;
  extract::ImageCutterPanel* image_cutter_panel_ = nullptr;

  QTabWidget* side_tabs_ = nullptr;
  extract::ExtractOptionsPanel* options_panel_ = nullptr;
  extract::ExtractExportPanel* export_panel_ = nullptr;
  extract::ExtractQueuePanel* queue_panel_ = nullptr;
  extract::ExtractRecentsPanel* recents_panel_ = nullptr;
  extract::ExtractGalleryPanel* gallery_panel_ = nullptr;

  QTimer* job_poll_timer_ = nullptr;
  std::vector<std::string> active_run_ids_;
  std::string pending_stitch_run_id_;
  bool pending_stitch_after_enqueue_ = false;
  std::string pending_stitch_shot_id_;
  QString running_text_;  // last progress text written, so other messages are not overwritten
  std::function<bool(int)> close_prompt_;
  std::string active_export_id_;
  std::string last_extract_job_id_;
  std::string last_export_job_id_;
  std::string last_snapshot_path_;
  std::string last_export_output_path_;
  std::string active_folder_path_;
  std::string data_root_;
  QString last_browse_dir_;
  bool active_is_folder_ = false;
  bool restoring_session_ = false;

  ApiClient* api_ = nullptr;
};

// `rp::dashboard::Screen` adapter registered with MainWindow under id `"extract"`.
class ExtractScreen final : public Screen {
 public:
  explicit ExtractScreen(QWidget* parent = nullptr);
  ~ExtractScreen() override;

  ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_.data(); }
  void attach(const ScreenContext& ctx) override;
  void on_activated(const NavigationRequest& request) override;
  void on_deactivated() override;
  bool can_close() override;
  std::vector<ScreenCommand> commands() override;
  std::vector<ShortcutHint> shortcuts() const override;
  void on_layout_reset() override;
  bool uses_custom_session_state() const override { return true; }
  std::string save_session_state() const override;
  void restore_session_state(const std::string& state) override;

  void open_video(const QString& path, bool start_paused = true);
  void open_folder(const QString& dir_path);
  void open_dropped_paths(const QStringList& local_paths);

  ExtractScreenWidget* extract_widget() const { return widget_.data(); }
  extract::ExtractPlayerWidget* player() const { return widget_ ? widget_->player() : nullptr; }
  extract::ExtractOptionsPanel* options_panel() const {
    return widget_ ? widget_->options_panel() : nullptr;
  }
  extract::ExtractExportPanel* export_panel() const {
    return widget_ ? widget_->export_panel() : nullptr;
  }
  extract::ExtractQueuePanel* queue_panel() const {
    return widget_ ? widget_->queue_panel() : nullptr;
  }
  extract::ExtractRecentsPanel* recents_panel() const {
    return widget_ ? widget_->recents_panel() : nullptr;
  }
  extract::ExtractGalleryPanel* gallery_panel() const {
    return widget_ ? widget_->gallery_panel() : nullptr;
  }

 private:
  void persist_session();
  void load_persisted_session_once();
  void apply_wheel_seek_preference();
  void unsubscribe_settings();

  QPointer<ExtractScreenWidget> widget_;
  ScreenContext ctx_{};
  bool session_loaded_ = false;
  int settings_sub_ = 0;
  int account_sub_ = 0;
  bool syncing_wheel_pref_ = false;
};

}  // namespace rp::dashboard
