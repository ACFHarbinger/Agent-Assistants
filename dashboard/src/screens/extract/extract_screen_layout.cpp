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

namespace rp::dashboard {
using namespace detail_extract_screen;

void ExtractScreenWidget::build_output_row(QWidget* page, QVBoxLayout* root) {
  auto* row = new QHBoxLayout();
  row->setSpacing(6);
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
  auto* column = new QWidget(parent);
  auto* col = new QVBoxLayout(column);
  col->setContentsMargins(0, 0, 0, 0);
  col->setSpacing(2);
  player_ = new extract::ExtractPlayerWidget(column);
  col->addWidget(player_, 1);

  auto* strip = new QFrame(column);
  strip->setObjectName("extractActionStrip");
  auto* strip_layout = new QVBoxLayout(strip);
  strip_layout->setContentsMargins(6, 0, 6, 4);
  auto* buttons = new QHBoxLayout();
  buttons->setSpacing(6);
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
  strip_mp4_btn_ = make("extractStripMp4", "MP4", "Export the range (minus cuts) as MP4");
  strip_gif_btn_ = make("extractStripGif", "GIF", "Export the range (minus cuts) as GIF");

  strip_hold_btn_ = new QToolButton(strip);
  strip_hold_btn_->setObjectName("extractStripHold");
  strip_hold_btn_->setText("Hold to Queue");
  strip_hold_btn_->setToolTip("Put the current settings On Hold in the Queue (arrow: GIF or MP4)");
  strip_hold_btn_->setPopupMode(QToolButton::MenuButtonPopup);
  strip_hold_btn_->setFocusPolicy(Qt::NoFocus);
  auto* hold_menu = new QMenu(strip_hold_btn_);
  auto* hold_extract = hold_menu->addAction("Hold Extract");
  auto* hold_gif = hold_menu->addAction("Hold GIF");
  hold_gif->setObjectName("extractHoldGif");
  auto* hold_mp4 = hold_menu->addAction("Hold MP4");
  hold_mp4->setObjectName("extractHoldMp4");
  strip_hold_btn_->setMenu(hold_menu);

  for (QWidget* w : {static_cast<QWidget*>(strip_snapshot_btn_),
                     static_cast<QWidget*>(strip_extract_btn_), static_cast<QWidget*>(strip_mp4_btn_),
                     static_cast<QWidget*>(strip_gif_btn_), static_cast<QWidget*>(strip_hold_btn_)}) {
    buttons->addWidget(w);
  }
  // Progress and status share the row, so the strip stays one line high.
  buttons->addSpacing(6);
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
  buttons->addWidget(run_progress_);
  buttons->addWidget(run_status_label_, 1);
  strip_layout->addLayout(buttons);
  col->addWidget(strip);

  // The export panel's own handlers run the output-folder check and the long-run
  // confirmation, so the strip shares its rules instead of copying them.
  connect(strip_snapshot_btn_, &QPushButton::clicked, this, [this]() {
    if (!export_panel_->can_snapshot()) return;
    player_->pause_playback();
    open_snapshot_frame_picker();
  });
  connect(strip_extract_btn_, &QPushButton::clicked, this,
          [this]() { export_panel_->on_extract(); });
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
  return column;
}

QWidget* ExtractScreenWidget::build_settings_page(QWidget* parent) {
  auto* scroll = new QScrollArea(parent);
  scroll->setObjectName("extractSettingsPage");
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* page = new QWidget(scroll);
  auto* v = new QVBoxLayout(page);
  v->setContentsMargins(4, 4, 4, 4);
  v->setSpacing(6);

  // Recent Extractions: [combo] [Load Config] [N] [+ Add Recent to Queue].
  auto* recents_box = new QGroupBox("Recent Extractions", page);
  auto* rr = new QHBoxLayout(recents_box);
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
  rr->addWidget(recents_n_spin_);
  rr->addWidget(add_btn);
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
  queue_panel_->retarget_hold_out_dir(dir.toStdString());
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
  strip_snapshot_btn_->setEnabled(export_panel_->can_snapshot());
  strip_extract_btn_->setEnabled(export_panel_->can_extract());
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

void ExtractScreenWidget::update_run_progress() {
  if (!run_progress_) return;
  bool pending = false;
  std::optional<extract::ServerJobEntry> job;
  for (const std::string* id : {&active_run_id_, &active_export_id_}) {
    if (id->empty()) continue;
    pending = true;
    if (auto found = queue_panel_->model().find_job(*id); found && !found->is_terminal()) {
      job = found;
      break;
    }
  }
  if (!pending) {
    run_progress_->hide();
    return;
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
      self->set_status(QString("Added %1 frame(s) from run %2 to the gallery.")
                           .arg(added)
                           .arg(job_id.left(8)));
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

// Available Media (min 200 px) and the workspace (min 200 px) share gallery_splitter_.
// On a short window, take the missing height from the output gallery pane below,
// down to its 140 px floor, before Available Media is sized.
void ExtractScreenWidget::make_room_for_media() {
  if (!output_splitter_ || !gallery_splitter_) return;
  const int need = 200 + 200 + gallery_splitter_->handleWidth();
  const int have = gallery_splitter_->height();
  const auto sizes = output_splitter_->sizes();
  if (have <= 0 || have >= need || sizes.size() != 2) return;
  const int give = std::min(need - have, std::max(0, sizes[1] - 140));
  if (give > 0) output_splitter_->setSizes({sizes[0] + give, sizes[1] - give});
}

}  // namespace rp::dashboard
