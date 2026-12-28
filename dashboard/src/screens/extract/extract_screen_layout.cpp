// Extract screen layout pieces that follow Image-Toolkit's Extract tab: the persistent
// Output folder row, the action strip under the player (Snapshot / Extract / MP4 / GIF /
// Hold, with inline progress), the one "Extraction Settings" side page headed by a
// recents combo, and the output-folder gallery loading. The panels keep their classes;
// this file only hosts and wires them.

#include <QComboBox>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>

#include "extract_screen_detail.hpp"
#include "screens/extract/player/flow_layout.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {
using namespace detail_extract_screen;

void ExtractScreenWidget::build_output_row(QWidget* page, QVBoxLayout* root) {
  auto* row = new QHBoxLayout();
  ui::theme_gaps(page, row, "space_sm");
  auto* caption = new QLabel("Output folder", page);
  out_dir_edit_ = new QLineEdit(page);
  out_dir_edit_->setObjectName("extractOutDirEdit");
  out_dir_edit_->setToolTip(
      "Where frames, snapshots and exports are written. Leave empty for the default shown. "
      "Also editable under Extraction Settings.");
  auto* browse_btn = new QPushButton("Browse…", page);
  auto* open_btn = new QPushButton("Open", page);
  open_btn->setToolTip("Open the output folder in the file manager");
  row->addWidget(caption);
  row->addWidget(out_dir_edit_, 1);
  row->addWidget(browse_btn);
  row->addWidget(open_btn);
  root->addLayout(row);

  // Commit on Return / focus out / Browse, not per keystroke: each commit reloads the gallery.
  connect(out_dir_edit_, &QLineEdit::editingFinished, this,
          &ExtractScreenWidget::commit_output_row);
  connect(browse_btn, &QPushButton::clicked, this, [this]() {
    const QString start = !out_dir_edit_->text().trimmed().isEmpty()
                              ? out_dir_edit_->text().trimmed()
                              : QString::fromStdString(resolve_effective_extract_root());
    const QString chosen =
        QFileDialog::getExistingDirectory(this, "Select Extract Output Folder", start);
    if (chosen.isEmpty()) return;
    out_dir_edit_->setText(chosen);
    commit_output_row();
  });
  connect(open_btn, &QPushButton::clicked, this,
          [this]() { open_out_dir(out_dir_edit_->text().trimmed()); });
}

QWidget* ExtractScreenWidget::build_player_column(QWidget* parent) {
  player_ = new extract::ExtractPlayerWidget(parent);
  return player_;
}

QWidget* ExtractScreenWidget::build_action_strip(QWidget* page) {
  auto* strip = new QFrame(page);
  strip->setObjectName("extractActionStrip");
  auto* strip_layout = new QVBoxLayout(strip);
  ui::theme_gaps(strip, strip_layout, "space_xxs", {"space_sm", "space_xxs"});
  // Wraps in a narrow window instead of forcing the window wider.
  auto* buttons = new extract::FlowLayout(nullptr, 6, 4);
  ui::theme_flow_gaps(strip, buttons, "space_sm", "space_xs");
  const auto make = [strip](const char* name, const QString& text, const QString& tip) {
    auto* btn = new QPushButton(text, strip);
    btn->setObjectName(QString::fromLatin1(name));
    btn->setToolTip(tip);
    btn->setFocusPolicy(Qt::NoFocus);  // Space stays play/pause.
    return btn;
  };
  strip_snapshot_btn_ = make("extractStripSnapshot", "Snapshot Frame",
                             "Pause and pick the exact frame to save. S saves the frame at the "
                             "playhead without the picker.");
  strip_extract_btn_ = make("extractStripExtract", "Extract Full Video",
                            "Extract frames from the range (minus cuts), or the whole video");
  strip_stitch_pan_btn_ = make("extractStripStitchPan", "Stitch this pan",
                               "Run current settings on the bounded player range and open in Stitch (Panorama)");
  strip_folder_btn_ = make("extractStripFolder", "Extract Folder",
                           "Extract frames from every video in the loaded folder, each in full");
  strip_folder_btn_->hide();
  strip_mp4_btn_ = make("extractStripMp4", "MP4", "Export the range (minus cuts) as MP4");
  strip_gif_btn_ = make("extractStripGif", "GIF", "Export the range (minus cuts) as GIF");

  strip_hold_btn_ = new QToolButton(strip);
  strip_hold_btn_->setObjectName("extractStripHold");
  strip_hold_btn_->setText("Hold to Queue");
  strip_hold_btn_->setToolTip("Put the current settings On Hold in the Queue (arrow: GIF, MP4 or folder)");
  strip_hold_btn_->setPopupMode(QToolButton::MenuButtonPopup);
  strip_hold_btn_->setFocusPolicy(Qt::NoFocus);
  auto* hold_menu = new QMenu(strip_hold_btn_);
  auto* hold_extract = hold_menu->addAction("Hold Extract");
  auto* hold_gif = hold_menu->addAction("Hold GIF");
  hold_gif->setObjectName("extractHoldGif");
  auto* hold_mp4 = hold_menu->addAction("Hold MP4");
  hold_mp4->setObjectName("extractHoldMp4");
  hold_folder_act_ = hold_menu->addAction("Hold Extract Folder");
  hold_folder_act_->setObjectName("extractHoldFolder");
  hold_folder_act_->setVisible(false);
  strip_hold_btn_->setMenu(hold_menu);

  auto* size_box = new QWidget(strip);
  auto* size_row = new QHBoxLayout(size_box);
  ui::theme_gaps(size_box, size_row, nullptr, {"space_sm", "0", "0", "0"});
  size_row->addWidget(new QLabel("Extract at", size_box));
  strip_size_combo_ = new QComboBox(size_box);
  strip_size_combo_->setObjectName("extractStripSize");
  strip_size_combo_->addItem("Native (original)", QStringLiteral("native"));
  strip_size_combo_->addItem("480p", QStringLiteral("480p"));
  strip_size_combo_->addItem("720p", QStringLiteral("720p"));
  strip_size_combo_->addItem("1080p", QStringLiteral("1080p"));
  strip_size_combo_->addItem("1440p", QStringLiteral("1440p"));
  strip_size_combo_->addItem("4K", QStringLiteral("4k"));
  strip_size_combo_->setToolTip(
      "Resolution of extracted frames, snapshots, MP4 and GIF. Native keeps the video's own "
      "resolution. Same setting as Output size under Extraction Settings.");
  strip_size_combo_->setFocusPolicy(Qt::NoFocus);
  size_row->addWidget(strip_size_combo_);

  for (QWidget* w : {static_cast<QWidget*>(strip_snapshot_btn_), static_cast<QWidget*>(strip_extract_btn_),
                     static_cast<QWidget*>(strip_stitch_pan_btn_),
                     static_cast<QWidget*>(strip_folder_btn_), static_cast<QWidget*>(strip_mp4_btn_),
                     static_cast<QWidget*>(strip_gif_btn_), static_cast<QWidget*>(strip_hold_btn_), size_box}) {
    buttons->addWidget(w);
  }
  strip_layout->addLayout(buttons);

  auto* status_row = new QHBoxLayout();
  run_progress_ = new QProgressBar(strip);
  run_progress_->setObjectName("extractRunProgress");
  run_progress_->setRange(0, 100);
  run_progress_->setMaximumWidth(160);
  run_progress_->hide();
  run_status_label_ = new QLabel(strip);
  run_status_label_->setObjectName("extractRunStatus");
  run_status_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  run_status_label_->setMinimumWidth(40);
  run_status_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  status_row->addWidget(run_progress_);
  status_row->addWidget(run_status_label_, 1);
  strip_layout->addLayout(status_row);

  // The export panel's own handlers run the output-folder check and the long-run
  // confirmation, so the strip shares its rules instead of copying them.
  connect(strip_snapshot_btn_, &QPushButton::clicked, this, [this]() {
    if (!export_panel_->can_snapshot()) return;
    player_->pause_playback();
    open_snapshot_frame_picker();
  });
  connect(strip_extract_btn_, &QPushButton::clicked, this,
          [this]() { submit_extract_now(); });
  connect(strip_stitch_pan_btn_, &QPushButton::clicked, this,
          &ExtractScreenWidget::trigger_stitch_this_pan);
  connect(strip_folder_btn_, &QPushButton::clicked, this,
          &ExtractScreenWidget::extract_loaded_folder);
  connect(strip_mp4_btn_, &QPushButton::clicked, this, [this]() { export_panel_->on_export_mp4(); });
  connect(strip_gif_btn_, &QPushButton::clicked, this, [this]() { export_panel_->on_export_gif(); });
  connect(strip_hold_btn_, &QToolButton::clicked, this,
          [this]() { on_hold_current_requested(extract::HoldKind::Extract); });
  connect(hold_extract, &QAction::triggered, this,
          [this]() { on_hold_current_requested(extract::HoldKind::Extract); });
  connect(hold_gif, &QAction::triggered, this,
          [this]() { on_hold_current_requested(extract::HoldKind::ExportGif); });
  connect(hold_mp4, &QAction::triggered, this,
          [this]() { on_hold_current_requested(extract::HoldKind::ExportMp4); });
  connect(hold_folder_act_, &QAction::triggered, this, &ExtractScreenWidget::hold_loaded_folder);
  connect(strip_size_combo_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
    const auto size = extract::parse_extract_size(strip_size_combo_->itemData(index).toString().toStdString());
    if (!size) return;
    auto opts = options_panel_->options();
    opts.size = *size;
    options_panel_->set_options(opts);
    export_panel_->set_options(options_panel_->options());
    if (!restoring_session_) emit session_dirty();
  });
  return strip;
}

QWidget* ExtractScreenWidget::build_settings_page(QWidget* parent) {
  auto* scroll = new QScrollArea(parent);
  scroll->setObjectName("extractSettingsPage");
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* page = new QWidget(scroll);
  auto* v = new QVBoxLayout(page);
  ui::theme_gaps(page, v, "space_sm", {"space_xs"});

  // Recent Extractions: [combo] [Load Config] for the one picked, and under it [N] [+ Add Recent to
  // Queue] for the newest ones. In one row they made the whole page wider than its side of the divider.
  auto* recents_box = new QGroupBox("Recent Extractions", page);
  auto* recents_rows = new QVBoxLayout(recents_box);
  auto* rr = new QHBoxLayout();
  auto* newest = new QHBoxLayout();
  recents_rows->addLayout(rr);
  recents_rows->addLayout(newest);
  recents_combo_ = new QComboBox(recents_box);
  recents_combo_->setObjectName("extractRecentsCombo");
  recents_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  recents_combo_->setMinimumContentsLength(16);
  recents_combo_->setPlaceholderText("No recent extractions");
  recents_combo_->setContextMenuPolicy(Qt::CustomContextMenu);
  recents_combo_->setToolTip("Right-click for Add to Queue, Load Config or Delete");
  auto* load_btn = new QPushButton("Load Config", recents_box);
  recents_n_spin_ = new QSpinBox(recents_box);
  recents_n_spin_->setRange(1, 100);
  recents_n_spin_->setValue(1);
  recents_n_spin_->setToolTip("How many of the newest recents to add to the queue");
  auto* add_btn = new QPushButton("+ Add Recent to Queue", recents_box);
  rr->addWidget(recents_combo_, 1);
  rr->addWidget(load_btn);
  newest->addWidget(recents_n_spin_);
  newest->addWidget(add_btn);
  newest->addStretch(1);
  v->addWidget(recents_box);

  // Options (Content tier and Ingest into catalog included, unchanged) then Export.
  options_panel_->setMinimumHeight(440);
  v->addWidget(options_panel_);
  v->addWidget(export_panel_);
  v->addStretch(1);
  scroll->setWidget(page);

  const auto current_id = [this]() { return recents_combo_->currentData().toString().toStdString(); };
  connect(load_btn, &QPushButton::clicked, this, [this, current_id]() {
    if (auto cfg = recents_panel_->model().load_config(current_id())) on_load_recent_config(*cfg);
  });
  connect(add_btn, &QPushButton::clicked, this, [this]() {
    const auto res = recents_panel_->model().pick_n_most_recent(
        static_cast<size_t>(recents_n_spin_->value()));
    for (const auto& entry : res.picked) on_add_recent_to_queue(entry);
    if (!res.notice.empty()) set_status(QString::fromStdString(res.notice));
  });
  connect(recents_combo_, &QComboBox::customContextMenuRequested, this,
          [this, current_id](const QPoint& pos) {
            const std::string id = current_id();
            if (id.empty()) return;
            QMenu menu(this);
            auto* act_queue = menu.addAction("Add this to Queue");
            auto* act_load = menu.addAction("Load this Config");
            menu.addSeparator();
            auto* act_del = menu.addAction("Delete from Recents");
            QAction* chosen = menu.exec(recents_combo_->mapToGlobal(pos));
            if (chosen == act_queue) {
              const auto res = recents_panel_->model().pick_single(id);
              for (const auto& entry : res.picked) on_add_recent_to_queue(entry);
              if (!res.notice.empty()) set_status(QString::fromStdString(res.notice));
            } else if (chosen == act_load) {
              if (auto cfg = recents_panel_->model().load_config(id)) on_load_recent_config(*cfg);
            } else if (chosen == act_del && recents_panel_->model().remove(id)) {
              recents_panel_->refresh_ui();
              refresh_recents_combo();
              if (!restoring_session_) emit session_dirty();
            }
          });
  return scroll;
}

void ExtractScreenWidget::wire_layout_signals() {
  connect(export_panel_, &extract::ExtractExportPanel::actions_refreshed, this,
          &ExtractScreenWidget::refresh_action_strip);
  connect(recents_panel_, &extract::ExtractRecentsPanel::recents_changed, this,
          &ExtractScreenWidget::refresh_recents_combo);
  refresh_action_strip();
  refresh_recents_combo();
  sync_output_row();
}

void ExtractScreenWidget::apply_out_dir(const QString& dir) {
  std::error_code ec;
  if (!dir.isEmpty() && std::filesystem::is_directory(std::filesystem::path(dir.toStdString()), ec) &&
      !ec) {
    load_output_folder_gallery(dir);
  } else if (dir.isEmpty()) {
    load_startup_gallery();
  }
  sync_output_row();
  if (!restoring_session_) emit session_dirty();
}

void ExtractScreenWidget::open_out_dir(const QString& dir) {
  QString target = dir;
  if (target.isEmpty()) target = QString::fromStdString(options_panel_->settings().default_out_dir);
  if (target.isEmpty()) target = QString::fromStdString(resolve_effective_extract_root());
  if (target.isEmpty()) return;
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(target.toStdString()), ec);
  QDesktopServices::openUrl(QUrl::fromLocalFile(target));
  set_status("Opened output folder: " + target);
}

void ExtractScreenWidget::commit_output_row() {
  const QString dir = out_dir_edit_->text().trimmed();
  auto opts = options_panel_->options();
  if (dir.toStdString() == opts.out_dir) return;
  opts.out_dir = dir.toStdString();
  options_panel_->set_options(opts);  // Silent: it does not emit out_dir_changed.
  export_panel_->set_options(options_panel_->options());
  apply_out_dir(dir);
}

void ExtractScreenWidget::sync_output_row() {
  if (!out_dir_edit_ || !options_panel_) return;
  const auto opts = options_panel_->options();
  const QString want = QString::fromStdString(opts.out_dir);
  if (!out_dir_edit_->hasFocus() && out_dir_edit_->text() != want) {
    const QSignalBlocker block(out_dir_edit_);
    out_dir_edit_->setText(want);
  }
  // Placeholder: where output goes when the field is empty.
  const std::string base = !options_panel_->settings().default_out_dir.empty()
                               ? options_panel_->settings().default_out_dir
                               : resolve_effective_extract_root();
  const std::string stem = (!opts.source.empty() && !opts.source_is_folder)
                               ? std::filesystem::path(opts.source).stem().string()
                               : std::string("<video name>");
  out_dir_edit_->setPlaceholderText(
      QString::fromStdString("Default: " + (std::filesystem::path(base) / stem).string()));
}

void ExtractScreenWidget::refresh_action_strip() {
  if (!strip_extract_btn_ || !export_panel_ || !options_panel_) return;
  const auto opts = options_panel_->options();
  const int64_t video_ms = export_panel_->video_duration_ms();
  const bool has_range = opts.range.has_value() && opts.range->valid();
  const int64_t eff_ms = extract::compute_effective_duration_ms(opts.range, video_ms, opts.cuts_ms);
  const QString dur = QString::fromStdString(extract::format_duration_short(eff_ms));
  const bool known = has_range || video_ms > 0;
  if (opts.source_is_folder) {
    strip_extract_btn_->setText("Extract Folder");
  } else {
    strip_extract_btn_->setText(has_range ? QString("Extract Range (%1)").arg(dur)
                                          : QString("Extract Full Video"));
  }
  const bool timed = known && !opts.source_is_folder;
  strip_mp4_btn_->setText(timed ? QString("MP4 (%1)").arg(dur) : QString("MP4"));
  strip_gif_btn_->setText(timed ? QString("GIF (%1)").arg(dur) : QString("GIF"));
  const bool folder_extra = !active_folder_path_.empty() && !opts.source_is_folder;
  const bool folder_ready = folder_extra && folder_media_grid_->video_count() > 0 &&
                            extract::validate_extract_output_dir(opts.out_dir, active_folder_path_).empty();
  strip_folder_btn_->setVisible(folder_extra);
  strip_folder_btn_->setEnabled(folder_ready);
  hold_folder_act_->setVisible(folder_extra);
  hold_folder_act_->setEnabled(folder_ready);
  {
    const QSignalBlocker block(strip_size_combo_);
    const int size_idx = strip_size_combo_->findData(QString::fromStdString(extract::to_string(opts.size)));
    strip_size_combo_->setCurrentIndex(std::max(0, size_idx));  // "player" is Native
  }
  strip_snapshot_btn_->setEnabled(export_panel_->can_snapshot());
  strip_extract_btn_->setEnabled(export_panel_->can_extract());
  if (strip_stitch_pan_btn_) strip_stitch_pan_btn_->setEnabled(export_panel_->can_extract());
  strip_mp4_btn_->setEnabled(export_panel_->can_export());
  strip_gif_btn_->setEnabled(export_panel_->can_export());
  strip_hold_btn_->setEnabled(export_panel_->can_extract());
  for (QAction* act : strip_hold_btn_->menu()->actions()) {
    if (act->objectName() == "extractHoldGif" || act->objectName() == "extractHoldMp4") {
      act->setEnabled(export_panel_->can_export());
    }
  }
}

void ExtractScreenWidget::refresh_recents_combo() {
  if (!recents_combo_) return;
  const QSignalBlocker block(recents_combo_);
  const QString keep = recents_combo_->currentData().toString();
  recents_combo_->clear();
  const auto& entries = recents_panel_->model().entries();
  for (size_t i = 0; i < entries.size(); ++i) {
    recents_combo_->addItem(QString::fromStdString(extract::format_recent_label(i + 1, entries[i])),
                            QString::fromStdString(entries[i].id));
  }
  const int idx = recents_combo_->findData(keep);
  recents_combo_->setCurrentIndex(idx >= 0 ? idx : (entries.empty() ? -1 : 0));
}

void ExtractScreenWidget::set_run_status(const QString& text) {
  export_panel_->set_status_text(text);
  if (run_status_label_) {
    run_status_label_->setText(text);
    run_status_label_->setToolTip(text);
  }
}

std::optional<extract::ServerJobEntry> ExtractScreenWidget::followed_extract_job() const {
  std::optional<extract::ServerJobEntry> waiting;
  for (const std::string& id : active_run_ids_) {
    auto found = queue_panel_->model().find_job(id);
    if (!found || found->is_terminal()) continue;
    if (found->state == "running") return found;
    if (!waiting) waiting = std::move(found);
  }
  return waiting;
}

void ExtractScreenWidget::update_run_progress() {
  if (!run_progress_) return;
  if (active_run_ids_.empty() && active_export_id_.empty()) {
    run_progress_->hide();
    return;
  }
  std::optional<extract::ServerJobEntry> job = followed_extract_job();
  if (!job && !active_export_id_.empty()) {
    if (auto found = queue_panel_->model().find_job(active_export_id_);
        found && !found->is_terminal()) {
      job = std::move(found);
    }
  }
  if (job && job->progress >= 0.0) {
    run_progress_->setRange(0, 100);
    run_progress_->setValue(static_cast<int>(job->progress * 100.0));
  } else {
    run_progress_->setRange(0, 0);  // Busy until the server reports progress.
  }
  run_progress_->show();
}

void ExtractScreenWidget::append_run_frames(const QString& job_id) {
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
      const size_t added =
          self->gallery_panel_->append_items(extract::parse_run_frames_response(parsed));
      QString status = QString("Added %1 frame(s) from run %2 to the gallery.")
                           .arg(added)
                           .arg(job_id.left(8));
      if (extract::listing_truncated(parsed)) status += QStringLiteral(" · list truncated");
      self->set_status(status);
    }
  });
}

void ExtractScreenWidget::load_startup_gallery() {
  if (!api_) return;
  const auto opts = options_panel_->options();
  const std::string dir = !opts.out_dir.empty()
                              ? opts.out_dir
                              : (!options_panel_->settings().default_out_dir.empty()
                                     ? options_panel_->settings().default_out_dir
                                     : resolve_effective_extract_root());
  std::error_code ec;
  if (!std::filesystem::is_directory(std::filesystem::path(dir), ec) || ec) return;
  load_output_folder_gallery(QString::fromStdString(dir));
}

void ExtractScreenWidget::sync_open_video_tiles() {
  if (!folder_media_grid_) return;
  QStringList paths;
  for (const auto& tab : player_->session().tabs()) paths << QString::fromStdString(tab.path);
  folder_media_grid_->set_open_video_paths(paths);
}

// Heights the page is laid out at. It scrolls when the window is shorter, so the output
// gallery shows rows of frames instead of being squeezed under Available Media.
void ExtractScreenWidget::fit_page_height() {
  if (!page_content_ || !folder_media_grid_) return;
  constexpr int kMedia = 280;
  constexpr int kWorkspace = 600;
  constexpr int kGallery = 620;
  page_content_->setMinimumHeight((folder_media_grid_->isHidden() ? 0 : kMedia) + kWorkspace + kGallery);
}

}  // namespace rp::dashboard
