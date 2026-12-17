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
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>




namespace rp::dashboard::extract {

void ExtractPlayerWidget::rebuild_chips_bar() {
  if (!chips_bar_) return;
  auto* layout = qobject_cast<QHBoxLayout*>(chips_bar_->layout());
  if (!layout) return;
  while (QLayoutItem* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  const auto* cur = session_.active();
  if (!cur || (cur->cuts.empty() && cur->tags.empty())) {
    chips_bar_->hide();
    return;
  }
  const auto fmt = session_.preferences().time_format;

  if (!cur->cuts.empty()) {
    layout->addWidget(new QLabel("Cuts:", chips_bar_));
    for (size_t i = 0; i < cur->cuts.size(); ++i) {
      const auto cut = cur->cuts[i];
      const QString txt = QString("[%1–%2]")
                              .arg(QString::fromStdString(format_time_ms(cut.start_ms, fmt)),
                                   QString::fromStdString(format_time_ms(cut.end_ms, fmt)));
      auto* btn = new QPushButton(txt, chips_bar_);
      btn->setFocusPolicy(Qt::NoFocus);
      btn->setContextMenuPolicy(Qt::CustomContextMenu);
      btn->setToolTip("Click to jump to cut start; right-click to edit/delete");
      connect(btn, &QPushButton::clicked, this, [this, s = cut.start_ms]() { seek_to_ms(s, true); });
      connect(btn, &QPushButton::customContextMenuRequested, this,
              [this, btn, i, cut, fmt](const QPoint& pos) {
                QMenu menu(this);
                auto* act_js = menu.addAction("Jump to Start");
                auto* act_je = menu.addAction("Jump to End");
                auto* act_es = menu.addAction("Edit Start…");
                auto* act_ee = menu.addAction("Edit End…");
                menu.addSeparator();
                auto* act_del = menu.addAction("Delete Cut");
                QAction* chosen = menu.exec(btn->mapToGlobal(pos));
                if (chosen == act_js) {
                  seek_to_ms(cut.start_ms, true);
                } else if (chosen == act_je) {
                  seek_to_ms(cut.end_ms, true);
                } else if (chosen == act_es || chosen == act_ee) {
                  const bool editing_start = (chosen == act_es);
                  bool ok = false;
                  const QString cur_str = QString::fromStdString(
                      format_time_ms(editing_start ? cut.start_ms : cut.end_ms, fmt));
                  const QString entered = QInputDialog::getText(
                      this, editing_start ? "Edit Cut Start" : "Edit Cut End",
                      "Please use MM:SS:mmm, MM:SS, or SS formats:", QLineEdit::Normal, cur_str, &ok);
                  if (!ok) return;
                  auto parsed = parse_time_ms(entered.toStdString());
                  if (!parsed.has_value()) {
                    emit status_message("Please use MM:SS:mmm, MM:SS, or SS formats.");
                    return;
                  }
                  const auto res = session_.edit_cut(
                      i, editing_start ? *parsed : cut.start_ms,
                      editing_start ? cut.end_ms : *parsed);
                  if (!res.ok) {
                    emit status_message(QString::fromStdString(res.message));
                    return;
                  }
                  refresh_ui_from_session();
                  emit cuts_changed();
                } else if (chosen == act_del) {
                  if (session_.remove_cut(i)) {
                    refresh_ui_from_session();
                    emit cuts_changed();
                  }
                }
              });
      layout->addWidget(btn);
    }
    auto* clear_cuts_btn = new QPushButton("Clear Cuts", chips_bar_);
    clear_cuts_btn->setFocusPolicy(Qt::NoFocus);
    connect(clear_cuts_btn, &QPushButton::clicked, this, [this]() {
      session_.clear_cuts();
      refresh_ui_from_session();
      emit cuts_changed();
    });
    layout->addWidget(clear_cuts_btn);
  }

  if (!cur->tags.empty()) {
    layout->addWidget(new QLabel("Tags:", chips_bar_));
    for (size_t i = 0; i < cur->tags.size(); ++i) {
      const auto tag = cur->tags[i];
      const QString txt = QString("%1 (%2)")
                              .arg(QString::fromStdString(tag.label),
                                   QString::fromStdString(format_time_ms(tag.time_ms, fmt)));
      auto* btn = new QPushButton(txt, chips_bar_);
      btn->setFocusPolicy(Qt::NoFocus);
      btn->setContextMenuPolicy(Qt::CustomContextMenu);
      btn->setToolTip("Click to jump to tag; right-click to edit/delete");
      connect(btn, &QPushButton::clicked, this, [this, t = tag.time_ms]() { seek_to_ms(t, true); });
      connect(btn, &QPushButton::customContextMenuRequested, this,
              [this, btn, i, tag, fmt](const QPoint& pos) {
                QMenu menu(this);
                auto* act_jump = menu.addAction("Jump");
                auto* act_edit = menu.addAction("Edit Tag…");
                menu.addSeparator();
                auto* act_del = menu.addAction("Delete Tag");
                QAction* chosen = menu.exec(btn->mapToGlobal(pos));
                if (chosen == act_jump) {
                  seek_to_ms(tag.time_ms, true);
                } else if (chosen == act_edit) {
                  bool ok1 = false;
                  const QString next_lbl = QInputDialog::getText(
                      this, "Edit Tag Label", "Tag label:", QLineEdit::Normal,
                      QString::fromStdString(tag.label), &ok1);
                  if (!ok1 || next_lbl.trimmed().isEmpty()) return;
                  bool ok2 = false;
                  const QString next_t = QInputDialog::getText(
                      this, "Edit Tag Time", "Please use MM:SS:mmm, MM:SS, or SS formats:",
                      QLineEdit::Normal, QString::fromStdString(format_time_ms(tag.time_ms, fmt)),
                      &ok2);
                  if (!ok2) return;
                  auto parsed = parse_time_ms(next_t.toStdString());
                  if (!parsed.has_value()) {
                    emit status_message("Please use MM:SS:mmm, MM:SS, or SS formats.");
                    return;
                  }
                  const auto res = session_.edit_tag(i, next_lbl.trimmed().toStdString(), *parsed);
                  if (!res.ok) {
                    emit status_message(QString::fromStdString(res.message));
                    return;
                  }
                  refresh_ui_from_session();
                  emit tags_changed();
                } else if (chosen == act_del) {
                  if (session_.remove_tag(i)) {
                    refresh_ui_from_session();
                    emit tags_changed();
                  }
                }
              });
      layout->addWidget(btn);
    }
    auto* clear_tags_btn = new QPushButton("Clear Tags", chips_bar_);
    clear_tags_btn->setFocusPolicy(Qt::NoFocus);
    connect(clear_tags_btn, &QPushButton::clicked, this, [this]() {
      session_.clear_tags();
      refresh_ui_from_session();
      emit tags_changed();
    });
    layout->addWidget(clear_tags_btn);
  }

  layout->addStretch(1);
  chips_bar_->show();
}

void ExtractPlayerWidget::show_context_menu(const QPoint& global_pos,
                                            std::optional<int64_t> at_ms) {
  const auto* cur = session_.active();
  if (!cur) return;
  const int64_t target_ms = at_ms.value_or(cur->current_ms);

  QMenu menu(this);
  if (!cur->tags.empty()) {
    QMenu* jump_menu = menu.addMenu("Jump to Tag");
    for (const auto& tag : cur->tags) {
      const QString lbl = QString("%1 (%2)")
                              .arg(QString::fromStdString(tag.label),
                                   QString::fromStdString(format_time_ms(
                                       tag.time_ms, session_.preferences().time_format)));
      QAction* act = jump_menu->addAction(lbl);
      const int64_t t = tag.time_ms;
      connect(act, &QAction::triggered, this, [this, t]() { seek_to_ms(t, true); });
    }
    menu.addSeparator();
  }

  QAction* add_tag_act = menu.addAction("Add Tag Here");
  QAction* set_start_act = menu.addAction("Set Range Start");
  QAction* set_end_act = menu.addAction("Set Range End");
  menu.addSeparator();
  QAction* cut_range_act = menu.addAction("Add Cut from Range");
  cut_range_act->setEnabled(session_.has_valid_range());
  QAction* snap_act = menu.addAction("Quick Snapshot");
  QAction* extract_act = menu.addAction("Extract Video Range");
  extract_act->setEnabled(session_.has_valid_range());
  QAction* ext_player_act = menu.addAction("Open in External Player");

  QAction* chosen = menu.exec(global_pos);
  if (chosen == add_tag_act) {
    seek_to_ms(target_ms, true);
    add_tag_here();
  } else if (chosen == set_start_act) {
    session_.set_start_ms(target_ms);
    refresh_ui_from_session();
  } else if (chosen == set_end_act) {
    session_.set_end_ms(target_ms);
    refresh_ui_from_session();
  } else if (chosen == cut_range_act) {
    add_cut_from_range();
  } else if (chosen == snap_act) {
    emit snapshot_requested(static_cast<qint64>(snap_to_frame_ms(target_ms, fps())));
  } else if (chosen == extract_act) {
    emit extract_range_requested();
  } else if (chosen == ext_player_act) {
    emit open_external_requested(active_video_path());
  }
}

bool ExtractPlayerWidget::is_text_input_widget(const QWidget* w) {
  if (!w) return false;
  return qobject_cast<const QLineEdit*>(w) != nullptr ||
         qobject_cast<const QAbstractSpinBox*>(w) != nullptr ||
         qobject_cast<const QTextEdit*>(w) != nullptr ||
         qobject_cast<const QPlainTextEdit*>(w) != nullptr ||
         qobject_cast<const QComboBox*>(w) != nullptr;
}

KeyCode ExtractPlayerWidget::map_qt_key(int qt_key) {
  switch (qt_key) {
    case Qt::Key_Space: return KeyCode::Space;
    case Qt::Key_Left: return KeyCode::Left;
    case Qt::Key_Right: return KeyCode::Right;
    case Qt::Key_Comma: return KeyCode::Comma;
    case Qt::Key_Period: return KeyCode::Period;
    case Qt::Key_BracketLeft: return KeyCode::BracketLeft;
    case Qt::Key_BracketRight: return KeyCode::BracketRight;
    case Qt::Key_Home: return KeyCode::Home;
    case Qt::Key_End: return KeyCode::End;
    case Qt::Key_Escape: return KeyCode::Escape;
    case Qt::Key_Return:
    case Qt::Key_Enter: return KeyCode::Return;
    case Qt::Key_Minus: return KeyCode::Minus;
    case Qt::Key_Plus: return KeyCode::Plus;
    case Qt::Key_Equal: return KeyCode::Equal;
    case Qt::Key_0: return KeyCode::Key0;
    case Qt::Key_A: return KeyCode::KeyA;
    case Qt::Key_B: return KeyCode::KeyB;
    case Qt::Key_C: return KeyCode::KeyC;
    case Qt::Key_F: return KeyCode::KeyF;
    case Qt::Key_L: return KeyCode::KeyL;
    case Qt::Key_M: return KeyCode::KeyM;
    case Qt::Key_S: return KeyCode::KeyS;
    case Qt::Key_T: return KeyCode::KeyT;
    case Qt::Key_W: return KeyCode::KeyW;
    default: return KeyCode::Unknown;
  }
}

bool ExtractPlayerWidget::dispatch_action(PlayerAction action) {
  const int64_t step_ms = session_.preferences().wheel_seek_ms;
  switch (action) {
    case PlayerAction::None:
      return false;
    case PlayerAction::TogglePlay:
      toggle_play();
      return true;
    case PlayerAction::SkipBack:
      mpv_->seek_relative_ms(-step_ms, true);
      return true;
    case PlayerAction::SkipForward:
      mpv_->seek_relative_ms(step_ms, true);
      return true;
    case PlayerAction::SkipBack10x:
      mpv_->seek_relative_ms(-step_ms * 10, true);
      return true;
    case PlayerAction::SkipForward10x:
      mpv_->seek_relative_ms(step_ms * 10, true);
      return true;
    case PlayerAction::FrameBack:
      frame_back_step();
      return true;
    case PlayerAction::FrameForward:
      frame_step();
      return true;
    case PlayerAction::SetRangeStart:
      set_range_start_here();
      return true;
    case PlayerAction::SetRangeEnd:
      set_range_end_here();
      return true;
    case PlayerAction::GoRangeStart:
      go_range_start();
      return true;
    case PlayerAction::GoRangeEnd:
      go_range_end();
      return true;
    case PlayerAction::SetAbLoopA:
      set_ab_a_here();
      return true;
    case PlayerAction::SetAbLoopB:
      set_ab_b_here();
      return true;
    case PlayerAction::ToggleAbLoop:
      toggle_ab_loop();
      return true;
    case PlayerAction::ClearAbLoop:
      clear_ab_loop();
      return true;
    case PlayerAction::Snapshot:
      emit snapshot_requested(static_cast<qint64>(snap_to_frame_ms(current_position_ms(), fps())));
      return true;
    case PlayerAction::ExtractRange:
      emit extract_range_requested();
      return true;
    case PlayerAction::ToggleMute:
      toggle_mute();
      return true;
    case PlayerAction::ToggleFullscreen:
      toggle_fullscreen();
      return true;
    case PlayerAction::ExitFullscreen:
      exit_fullscreen();
      return true;
    case PlayerAction::AddTag:
      add_tag_here();
      return true;
    case PlayerAction::AddCut:
      add_cut_from_range();
      return true;
    case PlayerAction::SpeedDown:
      set_playback_speed(step_playback_speed(
          session_.active() ? session_.active()->speed : 1.0, -1));
      return true;
    case PlayerAction::SpeedUp:
      set_playback_speed(step_playback_speed(
          session_.active() ? session_.active()->speed : 1.0, 1));
      return true;
    case PlayerAction::SpeedReset:
      set_playback_speed(1.0);
      return true;
    case PlayerAction::CloseActiveTab:
      if (session_.active_index() >= 0) {
        close_tab(session_.active_index());
      }
      return true;
  }
  return false;
}

bool ExtractPlayerWidget::eventFilter(QObject* watched, QEvent* event) {
  // Keys for an open dropdown or menu are its own. Qt picks a dropdown item on the Return's
  // ShortcutOverride and closes the popup first, so the KeyPress that follows is claimed too.
  const QEvent::Type type = event->type();
  if (type == QEvent::ShortcutOverride) {
    auto* ke = static_cast<QKeyEvent*>(event);
    // Only set here: the same event propagates to parents after the popup has closed.
    if (QApplication::activePopupWidget()) popup_key_ = ke->key();
  } else if (type == QEvent::KeyRelease) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (!ke->isAutoRepeat() && ke->key() == popup_key_) popup_key_ = 0;
  }
  if (type == QEvent::KeyPress && isVisible()) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (QApplication::activePopupWidget() || (popup_key_ != 0 && ke->key() == popup_key_)) {
      return QWidget::eventFilter(watched, event);
    }
    const QWidget* focus_w = QApplication::focusWidget();
    // Only handle keys belonging to our window.
    if (focus_w && focus_w->window() != window()) {
      return QWidget::eventFilter(watched, event);
    }

    KeyInput ki;
    ki.key = map_qt_key(ke->key());
    ki.shift = ke->modifiers().testFlag(Qt::ShiftModifier);
    ki.ctrl = ke->modifiers().testFlag(Qt::ControlModifier);
    ki.alt = ke->modifiers().testFlag(Qt::AltModifier);
    ki.meta = ke->modifiers().testFlag(Qt::MetaModifier);
    ki.in_text_input = is_text_input_widget(focus_w);
    ki.modal_open = (QApplication::activeModalWidget() != nullptr);
    ki.is_fullscreen = fullscreen_;

    const PlayerAction act = resolve_player_shortcut(ki);
    if (act != PlayerAction::None && dispatch_action(act)) {
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void ExtractPlayerWidget::refresh_subtitle_tracks() {
  if (!subs_combo_) return;
  const auto tracks = mpv_->engine().subtitle_tracks();
  const qlonglong current = mpv_->engine().current_subtitle_track();
  subs_combo_->blockSignals(true);
  subs_combo_->clear();
  subs_combo_->addItem("Subs: off", QVariant::fromValue<qlonglong>(0));
  for (const auto& [id, label] : tracks) {
    subs_combo_->addItem(QString::fromStdString(label), QVariant::fromValue<qlonglong>(id));
  }
  const int sel = subs_combo_->findData(QVariant::fromValue<qlonglong>(current));
  subs_combo_->setCurrentIndex(sel >= 0 ? sel : 0);
  subs_combo_->setEnabled(!tracks.empty());
  subs_combo_->blockSignals(false);
}

}  // namespace rp::dashboard::extract
