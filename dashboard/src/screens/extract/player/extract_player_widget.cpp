#include "extract_player_widget.hpp"
#include "flow_layout.hpp"
#include "ui/frame/content_height.hpp"
#include "ui/theme/theme_metrics.hpp"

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

ExtractPlayerWidget::ExtractPlayerWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  wire_signals();
  refresh_ui_from_session();
  if (qApp) {
    qApp->installEventFilter(this);
  }
}

ExtractPlayerWidget::~ExtractPlayerWidget() {
  if (qApp) {
    qApp->removeEventFilter(this);
  }
}

void ExtractPlayerWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"space_sm"});

  // 1. Multi-video tabs strip (parity rows 12-16).
  tabs_ = new VideoTabsWidget(this);
  root->addWidget(tabs_);

  // 2. Embedded libmpv OpenGL video surface (centered when Player Size preset is active; row 30).
  video_host_ = new QWidget(this);
  video_host_->setStyleSheet("background-color: #0b0d12;");
  auto* host_layout = new QVBoxLayout(video_host_);
  host_layout->setContentsMargins(0, 0, 0, 0);
  mpv_ = new MpvWidget(video_host_);
  host_layout->addWidget(mpv_, 1);
  root->addWidget(video_host_, 1);

  // 3. Scrub bar + TimeInput + Duration + Format selector.
  auto* timeline_row = new QHBoxLayout();
  ui::theme_gaps(this, timeline_row, "space_md");

  time_input_ = new TimeInputWidget(this);
  timeline_row->addWidget(time_input_);

  scrub_ = new ScrubBarWidget(this);
  timeline_row->addWidget(scrub_, 1);

  duration_label_ = new QLabel("/ 00:00:000", this);
  duration_label_->setStyleSheet("font-family: monospace;");
  timeline_row->addWidget(duration_label_);

  time_fmt_combo_ = new QComboBox(this);
  time_fmt_combo_->addItem("m:s:ms", static_cast<int>(TimeDisplayFormat::MsMs));
  time_fmt_combo_->addItem("h:m:s", static_cast<int>(TimeDisplayFormat::Hms));
  time_fmt_combo_->addItem("ms", static_cast<int>(TimeDisplayFormat::Milliseconds));
  time_fmt_combo_->addItem("us", static_cast<int>(TimeDisplayFormat::Microseconds));
  time_fmt_combo_->setToolTip("Extractor Time Display Format");
  timeline_row->addWidget(time_fmt_combo_);

  root->addLayout(timeline_row);

  // 4. Main transport toolbar.
  // Wraps onto a second line only when the player column is too narrow for one.
  auto* transport = new FlowLayout(nullptr, 6, 4);
  ui::theme_flow_gaps(this, transport, "space_sm", "space_xs");

  auto make_btn = [this](const QString& text, const QString& tip) {
    auto* btn = new QPushButton(text, this);
    btn->setToolTip(tip);
    btn->setFocusPolicy(Qt::NoFocus);  // Prevent Space key from re-clicking focused buttons.
    return btn;
  };

  play_btn_ = make_btn("Play", "Play / Pause (Space)");
  play_btn_->setCheckable(true);
  frame_back_btn_ = make_btn("◀|", "Step back 1 frame (, or Shift+Left)");
  frame_fwd_btn_ = make_btn("|▶", "Step forward 1 frame (. or Shift+Right)");
  skip_back_btn_ = make_btn("« Back", "Jump back by configured amount");

  skip_amount_spin_ = new QDoubleSpinBox(this);
  skip_amount_spin_->setRange(0.01, 3600.0);
  skip_amount_spin_->setDecimals(2);
  skip_amount_spin_->setValue(session_.preferences().skip_amount);
  skip_amount_spin_->setFixedWidth(70);
  skip_amount_spin_->setToolTip("Skip step amount");

  skip_unit_combo_ = new QComboBox(this);
  skip_unit_combo_->addItem("ms", static_cast<int>(SkipUnit::Milliseconds));
  skip_unit_combo_->addItem("s", static_cast<int>(SkipUnit::Seconds));
  skip_unit_combo_->addItem("m", static_cast<int>(SkipUnit::Minutes));
  skip_unit_combo_->addItem("us", static_cast<int>(SkipUnit::Microseconds));
  skip_unit_combo_->setCurrentIndex(1);  // seconds

  skip_fwd_btn_ = make_btn("Skip »", "Skip ahead by configured amount");

  speed_combo_ = new QComboBox(this);
  for (double s : playback_speed_presets()) {
    speed_combo_->addItem(QString::number(s, 'g', 3) + "x", s);
  }
  speed_combo_->setCurrentText("1x");
  speed_combo_->setToolTip("Playback speed (- / + / 0)");

  // Playback loop (A/B) behind one menu button so it does not need its own row.
  loop_btn_ = new QToolButton(this);
  loop_btn_->setObjectName("extractLoopButton");
  loop_btn_->setText("Loop");
  loop_btn_->setPopupMode(QToolButton::InstantPopup);
  loop_btn_->setFocusPolicy(Qt::NoFocus);
  loop_btn_->setToolTip(
      "Playback loop between Loop A and Loop B while you inspect the clip (A, B, L). "
      "Extraction still uses Start/End.");
  auto* loop_menu = new QMenu(loop_btn_);
  ab_a_act_ = loop_menu->addAction("Loop A [00:00]");
  ab_a_act_->setToolTip("Set playback-loop in-point at the playhead (A). Not the extraction Start.");
  ab_b_act_ = loop_menu->addAction("Loop B [00:00]");
  ab_b_act_->setToolTip("Set playback-loop out-point at the playhead (B). Not the extraction End.");
  ab_toggle_act_ = loop_menu->addAction("Loop on/off (L)");
  ab_toggle_act_->setCheckable(true);
  ab_clear_act_ = loop_menu->addAction("Clear loop (Shift+A)");
  loop_menu->setToolTipsVisible(true);
  loop_btn_->setMenu(loop_menu);

  mute_btn_ = make_btn("Muted", "Mute / Unmute (M)");
  mute_btn_->setCheckable(true);
  mute_btn_->setChecked(true);

  volume_slider_ = new QSlider(Qt::Horizontal, this);
  volume_slider_->setRange(0, 100);
  volume_slider_->setValue(0);
  volume_slider_->setFixedWidth(84);
  volume_slider_->setToolTip("Volume (0-100)");

  wheel_step_spin_ = new QSpinBox(this);
  wheel_step_spin_->setRange(static_cast<int>(kMinWheelSeekMs), static_cast<int>(kMaxWheelSeekMs));
  wheel_step_spin_->setSingleStep(50);
  wheel_step_spin_->setSuffix(" ms");
  wheel_step_spin_->setValue(static_cast<int>(session_.preferences().wheel_seek_ms));
  wheel_step_spin_->setFixedWidth(96);
  wheel_step_spin_->setToolTip("Mouse wheel & Left/Right arrow seek step (10-60000 ms)");

  resolution_combo_ = new QComboBox(this);
  resolution_combo_->setObjectName("extractPlayerResolution");
  resolution_combo_->addItem("Video: Native", 0);
  for (const int lines : {2160, 1440, 1080, 720, 480, 360}) {
    resolution_combo_->addItem(lines == 2160 ? QString("Video: 4K") : QString("Video: %1p").arg(lines), lines);
  }
  resolution_combo_->setToolTip(
      "Resolution the video plays at in this player (never scaled up). Extracted files use "
      "\"Extract at\" below.");
  resolution_combo_->setFocusPolicy(Qt::NoFocus);

  vertical_player_check_ = new QCheckBox("Vert", this);
  vertical_player_check_->setToolTip("Portrait 9:16 player viewport (parity row 30)");
  vertical_player_check_->setFocusPolicy(Qt::NoFocus);

  fullscreen_btn_ = make_btn("Fullscreen", "Toggle Fullscreen (F, Esc to exit)");
  // Short labels do not need the style's 80 px minimum button width.
  play_btn_->setMaximumWidth(64);
  frame_back_btn_->setMaximumWidth(40);
  frame_fwd_btn_->setMaximumWidth(40);

  transport->addWidget(play_btn_);
  transport->addWidget(frame_back_btn_);
  transport->addWidget(frame_fwd_btn_);
  transport->addWidget(skip_back_btn_);
  transport->addWidget(skip_amount_spin_);
  transport->addWidget(skip_unit_combo_);
  transport->addWidget(skip_fwd_btn_);
  transport->addWidget(speed_combo_);
  subs_combo_ = new QComboBox(this);
  subs_combo_->setToolTip("Subtitles (off by default)");
  subs_combo_->addItem("Subs: off", QVariant::fromValue<qlonglong>(0));
  connect(subs_combo_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
    mpv_->engine().set_subtitle_track(subs_combo_->itemData(idx).toLongLong());
  });
  transport->addWidget(subs_combo_);
  transport->addWidget(loop_btn_);
  // Audio / size / fullscreen share the transport row (Image-Toolkit keeps two rows under the video).
  transport->add_stretch_marker();
  transport->addWidget(mute_btn_);
  transport->addWidget(volume_slider_);
  transport->addWidget(wheel_step_spin_);
  transport->addWidget(resolution_combo_);
  transport->addWidget(vertical_player_check_);
  transport->addWidget(fullscreen_btn_);
  root->addLayout(transport);

  connect(resolution_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) {
            if (updating_controls_) return;
            set_video_height(resolution_combo_->currentData().toInt());
          });
  connect(vertical_player_check_, &QCheckBox::toggled, this, [this](bool checked) {
    if (updating_controls_) return;
    set_player_size(QString("Fit"), checked);
  });

  // 5. Range / Cuts / Tags quick strip (parity rows 33, 37-42).
  auto* range_row = new FlowLayout(nullptr, 6, 4);
  ui::theme_flow_gaps(this, range_row, "space_sm", "space_xs");

  auto* range_caption = new QLabel("Extraction range", this);
  range_caption->setObjectName("extractRangeCaption");
  range_caption->setStyleSheet("color: #9aa7bd; font-weight: 600;");
  range_caption->setToolTip(
      "Start/End of the range that Extract will use. Cuts have their own Cut Start/End marks. "
      "Not the playback loop.");
  set_start_btn_ = make_btn("Start [00:00]", "Set extraction start at playhead ([)");
  go_start_btn_ = make_btn("Go", "Jump to extraction start and pause (Home)");
  set_end_btn_ = make_btn("End [00:00]", "Set extraction end at playhead (])");
  go_end_btn_ = make_btn("Go", "Jump to extraction end and pause (End)");
  clear_range_btn_ = make_btn("Clear range", "Clear extraction Start/End markers");
  cut_start_btn_ = make_btn("Set Cut Start", "Mark where the next cut starts, at the playhead");
  cut_end_btn_ = make_btn("Set Cut End", "Mark where the next cut ends, at the playhead");
  add_cut_btn_ = make_btn("Add Cut",
                          "Cut the marked section out of the extraction (needs Cut End after "
                          "Cut Start). C cuts the whole range instead.");
  add_tag_btn_ = make_btn("Add Tag", "Add named timeline tag at playhead (T)");
  go_start_btn_->setMaximumWidth(44);
  go_end_btn_->setMaximumWidth(44);

  range_info_label_ = new QLabel("No range selected", this);
  range_info_label_->setStyleSheet("color: #9aa7bd;");

  range_row->addWidget(range_caption);
  range_row->addWidget(set_start_btn_);
  range_row->addWidget(go_start_btn_);
  range_row->addWidget(set_end_btn_);
  range_row->addWidget(go_end_btn_);
  range_row->addWidget(clear_range_btn_);
  range_row->addWidget(cut_start_btn_);
  range_row->addWidget(cut_end_btn_);
  range_row->addWidget(add_cut_btn_);
  range_row->addWidget(add_tag_btn_);
  range_row->add_stretch_marker();
  range_row->addWidget(range_info_label_);
  root->addLayout(range_row);

  // 5b. Cuts & Tags interactive chips bar (auto-hidden when empty; parity rows 40 & 42).
  chips_bar_ = new QWidget(this);
  auto* chips_layout = new QHBoxLayout(chips_bar_);
  ui::theme_gaps(chips_bar_, chips_layout, "space_xs", {"0"});
  chips_bar_->hide();
  root->addWidget(chips_bar_);

  // 6. Status / error banner (parity row 13 & row 32).
  status_banner_ = new QLabel(this);
  status_banner_->setWordWrap(true);
  status_banner_->hide();
  root->addWidget(status_banner_);
  new ui::ContentHeight(this);  // the rows of controls wrap in a narrow column
}

void ExtractPlayerWidget::wire_signals() {
  // Tabs.
  connect(tabs_, &VideoTabsWidget::tab_selected, this, [this](int index) {
    if (session_.switch_to(index)) {
      apply_active_tab_to_engine(true);
      refresh_ui_from_session();
      emit active_video_changed(active_video_path());
    }
  });
  connect(tabs_, &VideoTabsWidget::tab_close_requested, this, &ExtractPlayerWidget::close_tab);
  connect(tabs_, &VideoTabsWidget::close_other_tabs_requested, this, [this](int keep) {
    session_.close_other_tabs(keep);
    apply_active_tab_to_engine(true);
    refresh_ui_from_session();
    emit active_video_changed(active_video_path());
  });

  // MpvWidget events -> session + UI.
  connect(mpv_, &MpvWidget::state_updated, this, [this](const MpvSnapshot& snap) {
    auto* cur = session_.active();
    if (cur && snap.current_path == cur->path) {
      const bool dur_changed =
          (snap.duration_ms != cur->duration_ms) || (std::abs(snap.fps - cur->fps) > 1e-4);
      cur->current_ms = snap.time_pos_ms;
      if (snap.duration_ms > 0) cur->duration_ms = snap.duration_ms;
      if (snap.fps > 0.0) cur->fps = snap.fps;
      cur->speed = snap.speed;
      cur->volume = snap.volume;
      cur->muted = snap.muted;

      if (!scrub_->is_dragging()) {
        scrub_->set_duration_ms(cur->duration_ms);
        scrub_->set_position_ms(cur->current_ms);
        time_input_->set_duration_ms(cur->duration_ms);
        time_input_->set_time_ms(cur->current_ms);
      }
      duration_label_->setText(
          "/ " + QString::fromStdString(
                     format_time_ms(cur->duration_ms, session_.preferences().time_format)));

      updating_controls_ = true;
      play_btn_->setChecked(!snap.paused);
      play_btn_->setText(snap.paused ? "Play" : "Pause");
      mute_btn_->setChecked(snap.muted);
      mute_btn_->setText(snap.muted ? "Muted" : "Sound");
      volume_slider_->setValue(snap.volume);
      updating_controls_ = false;

      if (snap.file_loaded_count != subs_loaded_count_) {
        subs_loaded_count_ = snap.file_loaded_count;
        refresh_subtitle_tracks();
      }
      emit position_changed(static_cast<qint64>(cur->current_ms));
      emit playback_state_changed(snap.paused);
      if (dur_changed && cur->duration_ms > 0) {
        emit duration_changed(static_cast<qint64>(cur->duration_ms), cur->fps);
      }
    }
  });

  connect(mpv_, &MpvWidget::wheel_seek_requested, this, [this](qint64 delta_ms) {
    mpv_->seek_relative_ms(delta_ms, true);
  });
  connect(mpv_, &MpvWidget::fullscreen_toggle_requested, this,
          &ExtractPlayerWidget::toggle_fullscreen);
  connect(mpv_, &MpvWidget::context_menu_requested, this, [this](const QPoint& global_pos) {
    show_context_menu(global_pos, std::nullopt);
  });
  connect(mpv_, &MpvWidget::error_occurred, this, [this](const QString& msg) {
    status_banner_->setText(msg);
    status_banner_->setStyleSheet("color: #ff6b81; padding: 2px 4px;");
    status_banner_->show();
    emit error_message(msg);
  });

  // Scrub bar (drag-scrub without reloading file).
  connect(scrub_, &ScrubBarWidget::scrub_started, this, [this](qint64) {
    was_playing_before_scrub_ = !mpv_->engine().snapshot().paused;
    if (was_playing_before_scrub_) {
      mpv_->pause();
    }
  });
  connect(scrub_, &ScrubBarWidget::scrub_moved, this, [this](qint64 ms) {
    mpv_->seek_absolute_ms(ms, true);
    time_input_->set_time_ms(ms);
  });
  connect(scrub_, &ScrubBarWidget::scrub_committed, this, [this](qint64 ms) {
    mpv_->seek_absolute_ms(ms, true);
    time_input_->set_time_ms(ms);
    if (was_playing_before_scrub_) {
      mpv_->play();
    }
  });
  connect(scrub_, &ScrubBarWidget::hover_thumbnail_requested, this,
          &ExtractPlayerWidget::hover_thumbnail_requested);
  connect(scrub_, &ScrubBarWidget::context_menu_requested, this,
          [this](const QPoint& global_pos, qint64 at_ms) {
            show_context_menu(global_pos, static_cast<int64_t>(at_ms));
          });

  // TimeInput & format selector.
  connect(time_input_, &TimeInputWidget::time_committed, this, [this](qint64 ms) {
    seek_to_ms(ms, false);
  });
  connect(time_input_, &TimeInputWidget::invalid_time_entered, this, [this](const QString&) {
    const QString msg = "Please use MM:SS:mmm, MM:SS, or SS formats.";
    status_banner_->setText(msg);
    status_banner_->setStyleSheet("color: #feca57; padding: 2px 4px;");
    status_banner_->show();
    emit status_message(msg);
  });
  connect(time_fmt_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (updating_controls_ || idx < 0) return;
    const auto fmt = static_cast<TimeDisplayFormat>(time_fmt_combo_->itemData(idx).toInt());
    session_.preferences().time_format = fmt;
    time_input_->set_display_format(fmt);
    scrub_->set_time_format(fmt);
    refresh_ui_from_session();
  });

  // Transport controls.
  connect(play_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::toggle_play);
  connect(frame_back_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::frame_back_step);
  connect(frame_fwd_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::frame_step);
  connect(skip_back_btn_, &QPushButton::clicked, this, [this]() {
    const int64_t delta = skip_delta_ms(session_.preferences().skip_amount,
                                        session_.preferences().skip_unit);
    mpv_->seek_relative_ms(-delta, true);
  });
  connect(skip_fwd_btn_, &QPushButton::clicked, this, [this]() {
    const int64_t delta = skip_delta_ms(session_.preferences().skip_amount,
                                        session_.preferences().skip_unit);
    mpv_->seek_relative_ms(delta, true);
  });
  connect(skip_amount_spin_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
    session_.preferences().skip_amount = v;
  });
  connect(skip_unit_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (idx >= 0) {
      session_.preferences().skip_unit =
          static_cast<SkipUnit>(skip_unit_combo_->itemData(idx).toInt());
    }
  });
  connect(speed_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (updating_controls_ || idx < 0) return;
    set_playback_speed(speed_combo_->itemData(idx).toDouble());
  });

  // A/B loop controls.
  connect(ab_a_act_, &QAction::triggered, this, &ExtractPlayerWidget::set_ab_a_here);
  connect(ab_b_act_, &QAction::triggered, this, &ExtractPlayerWidget::set_ab_b_here);
  connect(ab_toggle_act_, &QAction::triggered, this, &ExtractPlayerWidget::toggle_ab_loop);
  connect(ab_clear_act_, &QAction::triggered, this, &ExtractPlayerWidget::clear_ab_loop);

  // Audio & wheel & fullscreen.
  connect(mute_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::toggle_mute);
  connect(volume_slider_, &QSlider::valueChanged, this, [this](int v) {
    if (updating_controls_) return;
    set_volume(v);
  });
  connect(wheel_step_spin_, &QSpinBox::valueChanged, this, [this](int v) {
    session_.preferences().wheel_seek_ms =
        std::clamp<int64_t>(v, kMinWheelSeekMs, kMaxWheelSeekMs);
    mpv_->set_wheel_seek_ms(session_.preferences().wheel_seek_ms);
    if (!updating_controls_) {
      emit wheel_seek_step_changed(session_.preferences().wheel_seek_ms);
    }
  });
  connect(fullscreen_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::toggle_fullscreen);

  // Range / Cuts / Tags.
  connect(set_start_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::set_range_start_here);
  connect(go_start_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::go_range_start);
  connect(set_end_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::set_range_end_here);
  connect(go_end_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::go_range_end);
  connect(clear_range_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::clear_range);
  connect(cut_start_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::set_cut_start_here);
  connect(cut_end_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::set_cut_end_here);
  connect(add_cut_btn_, &QPushButton::clicked, this, &ExtractPlayerWidget::add_cut_from_marks);
  connect(add_tag_btn_, &QPushButton::clicked, this, [this]() { add_tag_here(); });
}

QString ExtractPlayerWidget::active_video_path() const {
  const auto* cur = session_.active();
  return cur ? QString::fromStdString(cur->path) : QString();
}

int64_t ExtractPlayerWidget::current_position_ms() const {
  const auto* cur = session_.active();
  return cur ? cur->current_ms : 0;
}

int64_t ExtractPlayerWidget::duration_ms() const {
  const auto* cur = session_.active();
  return cur ? cur->duration_ms : 0;
}

double ExtractPlayerWidget::fps() const {
  const auto* cur = session_.active();
  return cur ? cur->fps : 0.0;
}

QString ExtractPlayerWidget::save_session_json() const {
  return QString::fromStdString(session_.to_json());
}

bool ExtractPlayerWidget::restore_session_json(const QString& json) {
  if (!session_.from_json(json.toStdString())) {
    return false;
  }
  mpv_->set_wheel_seek_ms(session_.preferences().wheel_seek_ms);
  if (session_.active()) {
    apply_active_tab_to_engine(true);
  }
  refresh_ui_from_session();
  if (session_.active()) {
    emit active_video_changed(active_video_path());
  }
  return true;
}

}  // namespace rp::dashboard::extract
