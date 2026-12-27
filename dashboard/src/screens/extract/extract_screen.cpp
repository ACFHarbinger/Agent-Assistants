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
#include "ui/theme/theme_metrics.hpp"
#include "extract_screen_detail.hpp"






namespace rp::dashboard {
using namespace detail_extract_screen;



ExtractScreenWidget::ExtractScreenWidget(QWidget* parent) : QWidget(parent) {
  setAcceptDrops(true);
  build_ui();
  wire_signals();

  job_poll_timer_ = new QTimer(this);
  job_poll_timer_->setInterval(1000);
  connect(job_poll_timer_, &QTimer::timeout, this, &ExtractScreenWidget::poll_server_jobs);
}

ExtractScreenWidget::~ExtractScreenWidget() = default;

void ExtractScreenWidget::build_ui() {
  auto* outer = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  outer->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { poll_server_jobs(); });
  ui::theme_gaps(this, outer, "space_xs", {"space_xs"});

  mode_tabs_ = new QTabWidget(this);
  auto* video_page = new QWidget(mode_tabs_);
  auto* root = new QVBoxLayout(video_page);
  ui::theme_gaps(video_page, root, "space_sm", {"space_sm"});

  // Top source bar: Open Video / Open Folder / editable path + Load / Probe + probe readout.
  auto* top_bar = new QHBoxLayout();
  ui::theme_gaps(video_page, top_bar, "space_sm");
  auto* open_vid_btn = new QPushButton("Open Video…", video_page);
  auto* open_dir_btn = new QPushButton("Open Folder…", video_page);
  source_edit_ = new QLineEdit(video_page);
  source_edit_->setPlaceholderText("Drop a video or folder here, or paste a local path…");
  auto* load_btn = new QPushButton("Load", video_page);
  auto* probe_btn = new QPushButton("Probe", video_page);
  probe_label_ = new QLabel(video_page);
  probe_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);

  top_bar->addWidget(open_vid_btn);
  top_bar->addWidget(open_dir_btn);
  top_bar->addWidget(source_edit_, 1);
  top_bar->addWidget(load_btn);
  top_bar->addWidget(probe_btn);
  top_bar->addWidget(probe_label_);
  root->addLayout(top_bar);
  build_output_row(video_page, root);

  connect(open_vid_btn, &QPushButton::clicked, this, &ExtractScreenWidget::on_browse_video);
  connect(open_dir_btn, &QPushButton::clicked, this, &ExtractScreenWidget::on_browse_folder);
  connect(load_btn, &QPushButton::clicked, this, &ExtractScreenWidget::on_load_path_clicked);
  connect(source_edit_, &QLineEdit::returnPressed, this,
          &ExtractScreenWidget::on_load_path_clicked);
  connect(probe_btn, &QPushButton::clicked, this, &ExtractScreenWidget::on_probe_clicked);

  // Outer vertical splitter: [Available Media + workspace] over the output-folder Gallery,
  // which is always visible full width, like Image-Toolkit's Extract tab.
  // The page scrolls as a whole, so the workspace and the output gallery both keep a usable
  // height in any window. The action strip is pinned below it.
  auto* page_scroll = new QScrollArea(video_page);
  page_scroll->setObjectName("extractPageScroll");
  page_scroll->setWidgetResizable(true);
  page_scroll->setFrameShape(QFrame::NoFrame);
  page_content_ = new QWidget(page_scroll);
  auto* content = new QVBoxLayout(page_content_);
  content->setContentsMargins(0, 0, 0, 0);
  output_splitter_ = new QSplitter(Qt::Vertical, page_content_);
  output_splitter_->setObjectName("extractOutputSplitter");
  output_splitter_->setHandleWidth(6);
  output_splitter_->setChildrenCollapsible(false);

  // Lane 31: Vertical drag-resizable splitter holding Available Media gallery (top)
  // and the main Player | Side Panels workspace (bottom), persisted via LayoutStore & session.
  gallery_splitter_ = new QSplitter(Qt::Vertical, output_splitter_);
  gallery_splitter_->setHandleWidth(6);
  gallery_splitter_->setChildrenCollapsible(false);

  // Available Media thumbnail grid with off-UI-thread JPEG disk cache (rows 3, 4, 5, 6, 8; Lane 31).
  folder_media_grid_ = new extract::FolderMediaGridWidget(gallery_splitter_);
  folder_media_grid_->setMinimumHeight(160);
  folder_media_grid_->hide();
  gallery_splitter_->addWidget(folder_media_grid_);

  connect(folder_media_grid_, &extract::FolderMediaGridWidget::open_video_requested, this,
          [this](const QString& path) { open_video_file(path, true); });
  connect(folder_media_grid_, &extract::FolderMediaGridWidget::close_video_requested, this,
          [this](const QString& path) { player_->close_video_by_path(path); });
  connect(folder_media_grid_, &extract::FolderMediaGridWidget::open_external_requested, this,
          [this](const QString& path) {
            if (!path.isEmpty()) {
              QDesktopServices::openUrl(QUrl::fromLocalFile(path));
              set_status("Opened externally: " + path);
            }
          });

  // Main horizontal splitter: Player (left, #217) | Side panels (right, #218).
  // Wrapped in a frameless QScrollArea so the vertical gallery_splitter_ can
  // drag the Available Media gallery taller without being blocked by the
  // player/side-tabs minimumSizeHint on compact windows (Lane 31).
  auto* workspace_scroll = new QScrollArea(gallery_splitter_);
  workspace_scroll->setWidgetResizable(true);
  workspace_scroll->setFrameShape(QFrame::NoFrame);
  workspace_scroll->setMinimumHeight(360);

  splitter_ = new QSplitter(Qt::Horizontal, workspace_scroll);
  splitter_->setHandleWidth(6);

  splitter_->addWidget(build_player_column(splitter_));

  side_tabs_ = new QTabWidget(splitter_);
  options_panel_ = new extract::ExtractOptionsPanel(side_tabs_);
  export_panel_ = new extract::ExtractExportPanel(side_tabs_);
  queue_panel_ = new extract::ExtractQueuePanel(side_tabs_);
  recents_panel_ = new extract::ExtractRecentsPanel(side_tabs_);

  // Options and Export share one scrollable page, headed by the recents combo row.
  side_tabs_->addTab(build_settings_page(side_tabs_), "Extraction Settings");
  side_tabs_->addTab(queue_panel_, "Queue");
  side_tabs_->addTab(recents_panel_, "Recents");
  splitter_->addWidget(side_tabs_);

  splitter_->setStretchFactor(0, 6);
  splitter_->setStretchFactor(1, 4);
  workspace_scroll->setWidget(splitter_);
  gallery_splitter_->addWidget(workspace_scroll);
  // Available Media keeps its height when the page shrinks; the (scrolling) workspace gives.
  gallery_splitter_->setStretchFactor(0, 0);
  gallery_splitter_->setStretchFactor(1, 1);

  common::LayoutStore::bind_splitter("extract", "media", gallery_splitter_, {280, 600});
  common::LayoutStore::bind_splitter("extract", "main", splitter_, {680, 480});
  connect(gallery_splitter_, &QSplitter::splitterMoved, this, [this](int, int) {
    if (!restoring_session_) emit session_dirty();
  });
  connect(splitter_, &QSplitter::splitterMoved, this, [this](int, int) {
    if (!restoring_session_) emit session_dirty();
  });
  output_splitter_->addWidget(gallery_splitter_);
  gallery_panel_ = new extract::ExtractGalleryPanel(output_splitter_);
  gallery_panel_->setMinimumHeight(300);
  output_splitter_->addWidget(gallery_panel_);
  output_splitter_->setStretchFactor(0, 3);
  output_splitter_->setStretchFactor(1, 1);
  common::LayoutStore::bind_splitter("extract", "page", output_splitter_, {600, 620});
  content->addWidget(output_splitter_);
  page_scroll->setWidget(page_content_);
  root->addWidget(page_scroll, 1);
  root->addWidget(build_action_strip(video_page));
  fit_page_height();

  image_cutter_panel_ = new extract::ImageCutterPanel(mode_tabs_);
  image_cutter_panel_->set_default_out_root(resolve_effective_extract_root());

  mode_tabs_->addTab(video_page, "Video");
  mode_tabs_->addTab(image_cutter_panel_, "Image");
  outer->addWidget(mode_tabs_, 1);
}

void ExtractScreenWidget::wire_signals() {
  // Player -> Side panels
  connect(player_, &extract::ExtractPlayerWidget::active_video_changed, this,
          &ExtractScreenWidget::on_player_video_changed);
  connect(player_, &extract::ExtractPlayerWidget::position_changed, this,
          [this](qint64 ms) {
            const int64_t snapped = extract::snap_to_frame_ms(ms, player_->fps());
            export_panel_->set_current_time_ms(snapped);
          });
  connect(player_, &extract::ExtractPlayerWidget::duration_changed, this,
          [this](qint64 ms, double /*fps*/) { export_panel_->set_video_duration_ms(ms); });
  connect(player_, &extract::ExtractPlayerWidget::range_changed, this,
          &ExtractScreenWidget::on_player_range_changed);
  connect(player_, &extract::ExtractPlayerWidget::cuts_changed, this,
          &ExtractScreenWidget::on_player_cuts_changed);
  connect(player_, &extract::ExtractPlayerWidget::snapshot_requested, this,
          [this](qint64 snapped_ms) {
            export_panel_->set_current_time_ms(snapped_ms);
            const auto opts = options_panel_->options();
            if (opts.source.empty()) return;
            const auto payload =
                extract::build_snapshot_payload(opts, snapped_ms, options_panel_->settings());
            on_snapshot_requested(QString::fromStdString(json_util::json_stringify(payload)));
          });
  connect(player_, &extract::ExtractPlayerWidget::extract_range_requested, this, [this]() {
    submit_extract_now();
  });
  connect(player_, &extract::ExtractPlayerWidget::hover_thumbnail_requested, this,
          &ExtractScreenWidget::on_hover_thumbnail_requested);
  connect(player_, &extract::ExtractPlayerWidget::open_external_requested, this,
          [this](const QString& path) {
            if (!path.isEmpty()) {
              QDesktopServices::openUrl(QUrl::fromLocalFile(path));
              set_status("Opened externally: " + path);
            }
          });
  connect(player_, &extract::ExtractPlayerWidget::status_message, this,
          &ExtractScreenWidget::set_status);
  connect(player_, &extract::ExtractPlayerWidget::error_message, this, [this](const QString& msg) {
    set_status("Extract error: " + msg);
  });

  // Options & Settings -> Export / Queue / Recents / Gallery
  connect(options_panel_, &extract::ExtractOptionsPanel::options_changed, this,
          &ExtractScreenWidget::on_options_changed);
  connect(options_panel_, &extract::ExtractOptionsPanel::out_dir_changed, this,
          &ExtractScreenWidget::apply_out_dir);
  connect(options_panel_, &extract::ExtractOptionsPanel::open_out_dir_requested, this,
          &ExtractScreenWidget::open_out_dir);
  connect(options_panel_, &extract::ExtractOptionsPanel::settings_applied, this,
          &ExtractScreenWidget::on_settings_applied);

  // Export -> API / Queue
  connect(export_panel_, &extract::ExtractExportPanel::export_params_changed, this,
          [this](int gif_fps, double speed, bool keep_audio) {
            auto opts = options_panel_->options();
            opts.gif_fps = gif_fps;
            opts.export_speed = speed;
            opts.keep_audio = keep_audio;
            options_panel_->set_options(opts);
            if (!restoring_session_) emit session_dirty();
          });
  connect(export_panel_, &extract::ExtractExportPanel::snapshot_requested, this,
          &ExtractScreenWidget::on_snapshot_requested);
  connect(export_panel_, &extract::ExtractExportPanel::snapshot_picker_requested, this,
          &ExtractScreenWidget::open_snapshot_frame_picker);
  connect(export_panel_, &extract::ExtractExportPanel::extract_clicked, this,
          [this]() { submit_extract_now(); });
  connect(export_panel_, &extract::ExtractExportPanel::export_job_requested, this,
          &ExtractScreenWidget::on_export_job_requested);
  connect(export_panel_, &extract::ExtractExportPanel::hold_current_requested, this,
          &ExtractScreenWidget::on_hold_current_requested);

  // Queue -> API / Options / Gallery
  connect(queue_panel_, &extract::ExtractQueuePanel::start_hold_item_requested, this,
          &ExtractScreenWidget::on_start_hold_item);
  connect(queue_panel_, &extract::ExtractQueuePanel::cancel_server_job_requested, this,
          &ExtractScreenWidget::on_cancel_server_job);
  connect(queue_panel_, &extract::ExtractQueuePanel::load_job_config_requested, this,
          &ExtractScreenWidget::on_load_job_config);
  connect(queue_panel_, &extract::ExtractQueuePanel::view_job_frames_requested, this,
          &ExtractScreenWidget::on_view_job_frames);
  connect(queue_panel_, &extract::ExtractQueuePanel::queue_state_changed, this, [this]() {
    if (!restoring_session_) emit session_dirty();
  });

  // Recents -> Player / Options / Queue
  connect(recents_panel_, &extract::ExtractRecentsPanel::load_recent_config_requested, this,
          &ExtractScreenWidget::on_load_recent_config);
  connect(recents_panel_, &extract::ExtractRecentsPanel::add_recent_to_queue_requested, this,
          &ExtractScreenWidget::on_add_recent_to_queue);
  connect(recents_panel_, &extract::ExtractRecentsPanel::recents_changed, this, [this]() {
    if (!restoring_session_) emit session_dirty();
  });

  // Gallery -> Player / API / Stitch
  connect(gallery_panel_, &extract::ExtractGalleryPanel::jump_to_source_time_requested, this,
          [this](int64_t t_ms) { player_->seek_to_ms(t_ms, true); });
  connect(gallery_panel_, &extract::ExtractGalleryPanel::reload_extraction_params_requested, this,
          [this](const QString& run_id) {
            if (auto opts = queue_panel_->model().load_config_from_job(run_id.toStdString())) {
              on_load_job_config(*opts);
            }
          });
  connect(gallery_panel_, &extract::ExtractGalleryPanel::delete_paths_requested, this,
          &ExtractScreenWidget::on_delete_paths_requested);
  connect(gallery_panel_, &extract::ExtractGalleryPanel::send_to_stitch_requested, this,
          &ExtractScreenWidget::send_to_stitch_requested);
  connect(gallery_panel_, &extract::ExtractGalleryPanel::send_existing_frames_manifest_requested,
          this, &ExtractScreenWidget::send_stitch_manifest_requested);
  connect(gallery_panel_, &extract::ExtractGalleryPanel::run_and_stitch_requested, this,
          &ExtractScreenWidget::trigger_stitch_this_pan);
  connect(gallery_panel_, &extract::ExtractGalleryPanel::compare_selected_requested, this,
          &ExtractScreenWidget::compare_in_inspect_requested);
  connect(gallery_panel_, &extract::ExtractGalleryPanel::load_output_dir_requested, this,
          [this]() {
            const auto opts = options_panel_->options();
            const std::string chosen =
                !opts.out_dir.empty()
                    ? opts.out_dir
                    : (!options_panel_->settings().default_out_dir.empty()
                           ? options_panel_->settings().default_out_dir
                           : resolve_effective_extract_root());
            load_output_folder_gallery(QString::fromStdString(chosen));
          });
  connect(gallery_panel_, &extract::ExtractGalleryPanel::open_video_requested, this,
          [this](const QString& path) {
            if (!path.isEmpty()) open_video_file(path, false);
          });
  connect(gallery_panel_, &extract::ExtractGalleryPanel::thumbnail_size_changed, this,
          [this](int px) {
            auto s = options_panel_->settings();
            if (s.thumb_size != px) {
              s.thumb_size = px;
              options_panel_->set_settings(s);
              if (!restoring_session_) emit session_dirty();
            }
          });
  connect(gallery_panel_, &extract::ExtractGalleryPanel::status_message, this,
          &ExtractScreenWidget::set_status);

  connect(side_tabs_, &QTabWidget::currentChanged, this, [this](int) {
    if (!restoring_session_) emit session_dirty();
  });
  connect(mode_tabs_, &QTabWidget::currentChanged, this, [this](int) {
    if (!restoring_session_) emit session_dirty();
  });
  connect(image_cutter_panel_, &extract::ImageCutterPanel::config_changed, this, [this]() {
    if (!restoring_session_) emit session_dirty();
  });
  connect(image_cutter_panel_, &extract::ImageCutterPanel::status_message, this,
          &ExtractScreenWidget::set_status);
  connect(image_cutter_panel_, &extract::ImageCutterPanel::cut_completed, this,
          [this](const std::vector<extract::GalleryItem>& items) {
            if (!items.empty()) gallery_panel_->append_items(items);
          });
  wire_layout_signals();
}

void ExtractScreenWidget::open_video_file(const QString& path, bool start_paused) {
  const QString clean = path.trimmed();
  if (clean.isEmpty()) return;
  // The scanned folder and Available Media stay when a video from elsewhere opens
  // (Image-Toolkit keeps them until another folder is scanned).
  active_is_folder_ = false;
  source_edit_->setText(clean);
  player_->open_video(clean, start_paused);
  on_player_video_changed(clean);
}

void ExtractScreenWidget::open_dropped_paths(const QStringList& local_paths) {
  std::vector<std::string> raw;
  raw.reserve(static_cast<size_t>(local_paths.size()));
  for (const auto& p : local_paths) raw.push_back(p.toStdString());

  const auto classified = extract::classify_dropped_paths(raw);
  if (!classified.has_usable_media()) {
    set_status("Dropped files contained no supported video files or folders.");
    return;
  }
  if (!classified.video_files.empty()) {
    for (const auto& vf : classified.video_files) {
      open_video_file(QString::fromStdString(vf), true);
    }
    return;
  }
  if (!classified.folders.empty()) {
    open_episode_folder(QString::fromStdString(classified.folders.front()));
  }
}

void ExtractScreenWidget::probe_active_source() {
  on_probe_clicked();
}

extract::ExtractScreenSession ExtractScreenWidget::capture_session() const {
  extract::ExtractScreenSession s;
  s.active_video_is_folder = active_is_folder_;
  s.scanned_folder_path = active_folder_path_;
  s.active_video_path =
      active_is_folder_ ? active_folder_path_ : player_->active_video_path().toStdString();
  s.active_position_ms = player_->current_position_ms();
  s.active_duration_ms = player_->duration_ms();
  s.player_session_json = player_->save_session_json().toStdString();
  s.options = options_panel_->options();
  s.settings = options_panel_->settings();
  s.queue_state_json = queue_panel_->model().save_state_json();
  s.recents_json = recents_panel_->model().save_json();
  s.image_cutter_json = image_cutter_panel_->config().to_json();
  s.active_run_id = active_run_ids_.empty() ? std::string{} : active_run_ids_.back();
  s.top_tab_index = mode_tabs_->currentIndex();
  s.right_tab_index = side_tabs_->currentIndex();
  const auto sizes = splitter_->sizes();
  if (sizes.size() == 2 && (sizes[0] + sizes[1]) > 0) {
    s.splitter_ratio =
        static_cast<double>(sizes[0]) / static_cast<double>(sizes[0] + sizes[1]);
  }
  if (gallery_splitter_) {
    const auto gsizes = gallery_splitter_->sizes();
    if (gsizes.size() == 2 && gsizes[0] > 0 && (gsizes[0] + gsizes[1]) > 0) {
      s.gallery_splitter_ratio =
          static_cast<double>(gsizes[0]) / static_cast<double>(gsizes[0] + gsizes[1]);
    }
  }
  s.sanitize();
  return s;
}

}  // namespace rp::dashboard
