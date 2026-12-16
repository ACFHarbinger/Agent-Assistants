#include "extract_player_widget.hpp"

#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>




namespace rp::dashboard::extract {

void ExtractPlayerWidget::open_video(const QString& path, bool start_paused) {
  if (path.isEmpty()) return;
  status_banner_->hide();
  const std::string target = path.toStdString();
  const bool already_loaded =
      mpv_->engine().snapshot().loaded && mpv_->engine().snapshot().current_path == target;
  session_.open_or_activate(target);
  apply_active_tab_to_engine(!already_loaded);
  if (!start_paused) {
    mpv_->play();
  }
  refresh_ui_from_session();
  emit active_video_changed(active_video_path());
}

void ExtractPlayerWidget::close_tab(int index) {
  const auto res = session_.close_tab(index);
  if (!res.ok) {
    const QString msg = QString::fromStdString(res.message);
    status_banner_->setText(msg);
    status_banner_->setStyleSheet("color: #feca57; padding: 2px 4px;");
    status_banner_->show();
    emit status_message(msg);
    return;
  }
  status_banner_->hide();
  apply_active_tab_to_engine(true);
  refresh_ui_from_session();
  emit active_video_changed(active_video_path());
}

void ExtractPlayerWidget::close_video_by_path(const QString& path) {
  const std::string target = path.toStdString();
  const auto& all = session_.tabs();
  for (int i = 0; i < static_cast<int>(all.size()); ++i) {
    if (all[static_cast<size_t>(i)].path == target) {
      close_tab(i);
      return;
    }
  }
}

QString ExtractPlayerWidget::player_size_preset() const {
  return QString::fromStdString(session_.preferences().player_size);
}

bool ExtractPlayerWidget::is_vertical_player() const {
  return session_.preferences().vertical_player;
}

void ExtractPlayerWidget::set_player_size(const QString& preset, bool vertical) {
  const QString clean = preset.isEmpty() ? QString("Fit") : preset;
  session_.preferences().player_size = clean.toStdString();
  session_.preferences().vertical_player = vertical;
  if (player_size_combo_ && vertical_player_check_) {
    const bool prev = updating_controls_;
    updating_controls_ = true;
    const int idx = player_size_combo_->findData(clean);
    if (idx >= 0) player_size_combo_->setCurrentIndex(idx);
    vertical_player_check_->setChecked(vertical);
    updating_controls_ = prev;
  }
  apply_player_viewport_size();
}

void ExtractPlayerWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  apply_player_viewport_size();
}

void ExtractPlayerWidget::apply_player_viewport_size() {
  if (!mpv_ || !video_host_) return;
  auto* host_layout = qobject_cast<QVBoxLayout*>(video_host_->layout());
  const std::string& preset = session_.preferences().player_size;
  const bool vertical = session_.preferences().vertical_player;

  int target_w = 0;
  int target_h = 0;
  if (preset == "720p") {
    target_w = 1280;
    target_h = 720;
  } else if (preset == "1080p") {
    target_w = 1920;
    target_h = 1080;
  } else if (preset == "1440p") {
    target_w = 2560;
    target_h = 1440;
  } else if (preset == "4K") {
    target_w = 3840;
    target_h = 2160;
  }

  if (target_w == 0 || target_h == 0) {
    mpv_->setMinimumSize(320, 200);
    mpv_->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (host_layout) host_layout->setAlignment(mpv_, Qt::Alignment());
    mpv_->setToolTip("Player viewport: Fit");
    return;
  }

  if (vertical) std::swap(target_w, target_h);
  const QSize avail = video_host_->size();
  const int aw = std::max(320, avail.width());
  const int ah = std::max(200, avail.height());
  const double scale =
      std::min({1.0, static_cast<double>(aw) / target_w, static_cast<double>(ah) / target_h});
  const int fw = std::max(160, static_cast<int>(target_w * scale));
  const int fh = std::max(160, static_cast<int>(target_h * scale));
  mpv_->setFixedSize(fw, fh);
  if (host_layout) host_layout->setAlignment(mpv_, Qt::AlignCenter);
  mpv_->setToolTip(QString("Player viewport: %1 (%2×%3%4)")
                       .arg(QString::fromStdString(preset), QString::number(target_w),
                            QString::number(target_h), QString(vertical ? " portrait" : "")));
}

void ExtractPlayerWidget::seek_to_ms(qint64 ms, bool pause_after) {
  if (pause_after) {
    mpv_->pause();
  }
  mpv_->seek_absolute_ms(static_cast<int64_t>(ms), true);
  if (auto* cur = session_.active()) {
    cur->current_ms = std::max<int64_t>(0, static_cast<int64_t>(ms));
  }
  scrub_->set_position_ms(static_cast<int64_t>(ms));
  time_input_->set_time_ms(static_cast<int64_t>(ms));
}

void ExtractPlayerWidget::toggle_play() { mpv_->toggle_pause(); }
void ExtractPlayerWidget::pause_playback() { mpv_->pause(); }
void ExtractPlayerWidget::frame_step() { mpv_->frame_step(); }
void ExtractPlayerWidget::frame_back_step() { mpv_->frame_back_step(); }

void ExtractPlayerWidget::set_playback_speed(double speed) {
  const double clamped = clamp_playback_speed(speed);
  if (auto* cur = session_.active()) {
    cur->speed = clamped;
  }
  mpv_->set_speed(clamped);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::set_volume(int volume) {
  const int clamped = std::clamp(volume, 0, 100);
  if (auto* cur = session_.active()) {
    cur->volume = clamped;
    if (clamped > 0 && cur->muted) {
      cur->muted = false;
      mpv_->set_muted(false);
    }
  }
  mpv_->set_volume(clamped);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::toggle_mute() {
  bool next_muted = true;
  if (auto* cur = session_.active()) {
    cur->muted = !cur->muted;
    next_muted = cur->muted;
    if (!next_muted && cur->volume == 0) {
      cur->volume = 50;
      mpv_->set_volume(50);
    }
  } else {
    next_muted = !mpv_->engine().snapshot().muted;
  }
  mpv_->set_muted(next_muted);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::set_seek_step_ms(qint64 ms) {
  const int64_t clamped = std::clamp<int64_t>(ms, 10, 5000);
  session_.preferences().wheel_seek_ms = clamped;
  if (wheel_step_spin_) {
    const bool prev = updating_controls_;
    updating_controls_ = true;
    wheel_step_spin_->setValue(static_cast<int>(clamped));
    updating_controls_ = prev;
  }
}

void ExtractPlayerWidget::toggle_fullscreen() {
  if (fullscreen_) {
    exit_fullscreen();
    return;
  }
  QWidget* win = window();
  if (win) {
    win->showFullScreen();
  }
  fullscreen_ = true;
  fullscreen_btn_->setText("Exit Fullscreen");
}

void ExtractPlayerWidget::exit_fullscreen() {
  if (!fullscreen_) return;
  QWidget* win = window();
  if (win && win->isFullScreen()) {
    win->showNormal();
  }
  fullscreen_ = false;
  fullscreen_btn_->setText("Fullscreen");
}

void ExtractPlayerWidget::set_hover_thumbnail(qint64 ts_ms, const QImage& image) {
  scrub_->set_hover_thumbnail(static_cast<int64_t>(ts_ms), image);
}

void ExtractPlayerWidget::set_range_start_here() {
  session_.set_start_ms(current_position_ms());
  refresh_ui_from_session();
}

void ExtractPlayerWidget::set_range_end_here() {
  session_.set_end_ms(current_position_ms());
  refresh_ui_from_session();
}

void ExtractPlayerWidget::go_range_start() {
  const auto* cur = session_.active();
  if (cur && cur->start_ms.has_value()) {
    seek_to_ms(*cur->start_ms, true);  // Parity row 33: pause after jump.
  }
}

void ExtractPlayerWidget::go_range_end() {
  const auto* cur = session_.active();
  if (cur && cur->end_ms.has_value()) {
    seek_to_ms(*cur->end_ms, true);  // Parity row 33: pause after jump.
  }
}

void ExtractPlayerWidget::clear_range() {
  session_.clear_range();
  refresh_ui_from_session();
}

void ExtractPlayerWidget::set_ab_a_here() {
  session_.set_ab_a(current_position_ms());
  apply_active_tab_to_engine(false);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::set_ab_b_here() {
  session_.set_ab_b(current_position_ms());
  apply_active_tab_to_engine(false);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::toggle_ab_loop() {
  session_.toggle_ab_loop();
  apply_active_tab_to_engine(false);
  refresh_ui_from_session();
}

void ExtractPlayerWidget::clear_ab_loop() {
  session_.clear_ab_loop();
  mpv_->clear_ab_loop();
  refresh_ui_from_session();
}

void ExtractPlayerWidget::add_cut_from_range() {
  const auto res = session_.add_cut_from_range();
  if (!res.ok) {
    const QString msg = QString::fromStdString(res.message);
    status_banner_->setText(msg);
    status_banner_->setStyleSheet("color: #feca57; padding: 2px 4px;");
    status_banner_->show();
    emit status_message(msg);
    return;
  }
  status_banner_->hide();
  refresh_ui_from_session();
  emit cuts_changed();
}

void ExtractPlayerWidget::add_tag_here(const QString& label) {
  if (!session_.active()) return;
  QString final_label = label;
  if (final_label.isEmpty()) {
    const QString def = QString("Tag %1").arg(session_.active()->tags.size() + 1);
    bool ok = false;
    final_label = QInputDialog::getText(this, "Add Tag", "Tag name:", QLineEdit::Normal, def, &ok);
    if (!ok) return;
  }
  session_.add_tag(current_position_ms(), final_label.toStdString());
  refresh_ui_from_session();
  emit tags_changed();
}

void ExtractPlayerWidget::apply_active_tab_to_engine(bool load_file) {
  const auto* cur = session_.active();
  if (!cur) return;

  if (load_file) {
    mpv_->open_file(QString::fromStdString(cur->path), true, cur->current_ms);
  }
  mpv_->set_speed(cur->speed);
  mpv_->set_volume(cur->volume);
  mpv_->set_muted(cur->muted);
  if (cur->ab_loop.is_active()) {
    mpv_->set_ab_loop(cur->ab_loop.a_ms, cur->ab_loop.b_ms);
  } else {
    mpv_->clear_ab_loop();
  }
}

void ExtractPlayerWidget::refresh_ui_from_session() {
  updating_controls_ = true;
  tabs_->sync_from_session(session_);

  const auto fmt = session_.preferences().time_format;
  time_input_->set_display_format(fmt);
  scrub_->set_time_format(fmt);

  const auto* cur = session_.active();
  if (cur) {
    scrub_->set_duration_ms(cur->duration_ms);
    scrub_->set_position_ms(cur->current_ms);
    scrub_->set_range_ms(cur->start_ms, cur->end_ms);
    scrub_->set_ab_loop(cur->ab_loop);
    scrub_->set_cuts(cur->cuts);
    scrub_->set_tags(cur->tags);

    time_input_->set_duration_ms(cur->duration_ms);
    time_input_->set_time_ms(cur->current_ms);
    duration_label_->setText("/ " + QString::fromStdString(format_time_ms(cur->duration_ms, fmt)));

    const auto stamped = [&](const char* prefix, const std::optional<int64_t>& ms) {
      const QString time = ms.has_value()
                               ? QString::fromStdString(format_time_ms(*ms, fmt))
                               : QStringLiteral("00:00");
      return QString("%1 [%2]").arg(QString::fromLatin1(prefix), time);
    };
    set_start_btn_->setText(stamped("Start", cur->start_ms));
    set_end_btn_->setText(stamped("End", cur->end_ms));
    ab_a_act_->setText(stamped("Loop A", cur->ab_loop.a_ms));
    ab_b_act_->setText(stamped("Loop B", cur->ab_loop.b_ms));
    go_start_btn_->setEnabled(cur->start_ms.has_value());
    go_end_btn_->setEnabled(cur->end_ms.has_value());

    const bool valid_range = session_.has_valid_range();
    const int64_t eff_ms = session_.effective_range_duration_ms();
    if (valid_range) {
      range_info_label_->setText(QString("Range: %1 (%2 cuts, %3 tags)")
                                     .arg(QString::fromStdString(format_duration_short(eff_ms)),
                                          QString::number(cur->cuts.size()), QString::number(cur->tags.size())));
    } else {
      range_info_label_->setText(QString("No range (%1 cuts, %2 tags)")
                                     .arg(cur->cuts.size())
                                     .arg(cur->tags.size()));
    }
    emit range_changed(cur->start_ms.value_or(0), cur->end_ms.value_or(0), valid_range,
                       static_cast<qint64>(eff_ms));

    ab_toggle_act_->setChecked(cur->ab_loop.is_active());
    ab_toggle_act_->setEnabled(cur->ab_loop.a_ms.has_value() && cur->ab_loop.b_ms.has_value());
    loop_btn_->setText(cur->ab_loop.is_active() ? "Loop: on" : "Loop");

    // Sync speed combo.
    int best_idx = 0;
    double best_diff = 1e9;
    for (int i = 0; i < speed_combo_->count(); ++i) {
      const double diff = std::abs(speed_combo_->itemData(i).toDouble() - cur->speed);
      if (diff < best_diff) {
        best_diff = diff;
        best_idx = i;
      }
    }
    speed_combo_->setCurrentIndex(best_idx);

    mute_btn_->setChecked(cur->muted);
    mute_btn_->setText(cur->muted ? "Muted" : "Sound");
    volume_slider_->setValue(cur->volume);
  } else {
    scrub_->set_duration_ms(0);
    scrub_->set_position_ms(0);
    scrub_->set_range_ms(std::nullopt, std::nullopt);
    scrub_->set_ab_loop(AbLoopState{});
    scrub_->set_cuts({});
    scrub_->set_tags({});
    duration_label_->setText("/ 00:00:000");
    set_start_btn_->setText("Start [00:00]");
    set_end_btn_->setText("End [00:00]");
    ab_a_act_->setText("Loop A [00:00]");
    ab_b_act_->setText("Loop B [00:00]");
    go_start_btn_->setEnabled(false);
    go_end_btn_->setEnabled(false);
    ab_toggle_act_->setChecked(false);
    ab_toggle_act_->setEnabled(false);
    loop_btn_->setText("Loop");
    range_info_label_->setText("No video loaded");
  }
  updating_controls_ = false;
  if (player_size_combo_ && vertical_player_check_) {
    const bool prev = updating_controls_;
    updating_controls_ = true;
    const QString psize = QString::fromStdString(session_.preferences().player_size);
    int idx = player_size_combo_->findData(psize);
    if (idx < 0) idx = 0;  // Fit
    player_size_combo_->setCurrentIndex(idx);
    vertical_player_check_->setChecked(session_.preferences().vertical_player);
    updating_controls_ = prev;
    apply_player_viewport_size();
  }
  refresh_cut_marks_ui();
  rebuild_chips_bar();
}

}  // namespace rp::dashboard::extract
