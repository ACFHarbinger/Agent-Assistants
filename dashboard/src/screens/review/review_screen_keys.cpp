// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
#include "review_screen.hpp"

#include "core/global_shortcuts.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QChildEvent>
#include <QColor>
#include <QDateTime>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QFileInfo>
#include <QPalette>
#include <QSettings>
#include <QSizePolicy>
#include <QTimer>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "meta_panel_widget.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "clip_player_widget.hpp"
#define RP_REVIEW_CLIP_PLAYERS 1
#else
#define RP_REVIEW_CLIP_PLAYERS 0
#endif

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

void ReviewWidget::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
    // One press, one dismiss: leave a popup, combo, or text field before Close.
    // Close does not post a verdict. Auto-repeat must not skip that step.
    if (event->isAutoRepeat()) {
      event->accept();
      return;
    }
    if (QApplication::activePopupWidget() != nullptr) {
      QWidget::keyPressEvent(event);
      return;
    }
    if (defer_escape(focusWidget())) {
      event->accept();
      return;
    }
  }
  // Text edits keep their keys; the web flow only handles bare shortcuts.
  if (qobject_cast<QLineEdit*>(focusWidget()) || qobject_cast<QPlainTextEdit*>(focusWidget()) ||
      qobject_cast<QTextEdit*>(focusWidget())) {
    QWidget::keyPressEvent(event);
    return;
  }
  if (event->key() == Qt::Key_Z && event->modifiers() == Qt::ControlModifier) {
    event->accept();
    undo_last_bulk();
    return;
  }
  QString pressed = key_name(event);
  if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
    pressed = QKeySequence(event->key() | event->modifiers()).toString(QKeySequence::PortableText);
  }
  auto bound = [&](const char* id, const char* fallback) {
    if (!settings_) return std::string(fallback);
    return effective_shortcut_keys(settings_->value(shortcut_preference_key(id)), fallback);
  };
  const std::string mapped = remap_review_key(stdstr(pressed), bound("review.keep", "k"),
                                              bound("review.maybe", "m"), bound("review.reject", "r"));
  if (mapped.empty()) {
    QWidget::keyPressEvent(event);
    return;
  }
  const auto action = review_action_for_key(mapped, !open_key_.empty());
  if (!action.has_value()) {
    QWidget::keyPressEvent(event);
    return;
  }
  event->accept();
  switch (*action) {
    case ReviewAction::Prev: step_open(-1); break;
    case ReviewAction::Next: step_open(1); break;
    case ReviewAction::Close: close_item(); break;
    case ReviewAction::ToggleZoom:
      zoom_ = zoom_.has_value() ? std::optional<double>() : std::optional(1.0);
      rebuild_viewer();
      break;
    case ReviewAction::ZoomIn:
      zoom_ = std::min(4.0, (zoom_.value_or(1.0)) * 1.25);
      rebuild_viewer();
      break;
    case ReviewAction::ZoomOut:
      zoom_ = std::max(0.1, (zoom_.value_or(1.0)) * 0.8);
      rebuild_viewer();
      break;
    case ReviewAction::ZoomFit:
      zoom_.reset();
      rebuild_viewer();
      break;
    case ReviewAction::Keep:
    case ReviewAction::Maybe:
    case ReviewAction::Reject: {
      // Keyboard triage (#240): verdict the open item and advance, mouse-free.
      const std::string verdict = *action == ReviewAction::Keep   ? "keep"
                                  : *action == ReviewAction::Maybe ? "maybe"
                                                                   : "reject";
      const std::string key = open_key_;
      submit_verdict(verdict);
      if (!key.empty()) {
        QTimer::singleShot(0, this, [this, key] {
          if (open_key_ == key) step_open(1);
        });
      }
      break;
    }
  }
}

ReviewScreen::ReviewScreen() = default;

rp::dashboard::ScreenDescriptor ReviewScreen::descriptor() const {
  return {"review", "Review", "Art Review",
          "Review generated stills, clips and 3D models; keep/maybe/reject verdicts."};
}

void ReviewScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_.set_api_client(ctx.api);
  widget_.set_settings(ctx.settings);
  QObject::connect(&widget_, &ReviewWidget::figure_requested, &widget_,
                   [navigate = ctx.navigate](const QString& id) {
                     if (navigate) navigate({"figure_lab", {{"id", id.toStdString()}}});
                   });
  widget_.set_data_root(QString::fromStdString(ctx.data_root));
  widget_.set_repo_root(QString::fromStdString(ctx.repo_root));
  // Surface ReviewWidget status lines through the shell status bar when wired.
  QObject::connect(&widget_, &ReviewWidget::status_message, &widget_,
                   [ctx](const QString& msg) {
                     if (ctx.set_status) ctx.set_status(msg.toStdString());
                   });
}

void ReviewScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  // The shell's F5 calls on_activated with an empty param map. That must reload
  // the set already on screen. apply_nav() would clear the folder and the open
  // item. Deep links still carry params and are applied as navigation.
  if (request.params.empty()) {
    widget_.reload_now();
    return;
  }
  std::string hash = "#/" + request.screen_id;
  bool first = true;
  for (const auto& [key, value] : request.params) {
    hash += first ? "?" : "&";
    first = false;
    hash += key + "=" + value;
  }
  widget_.apply_nav_string(hash);
}

std::vector<rp::dashboard::ScreenCommand> ReviewScreen::commands() {
  return {
      {"review.refresh", "Refresh Library", "Review", "F5", "reload media verdicts thumbnails",
       [this]() { widget_.reload_now(); }},
      {"review.mark_shown_read", "Mark Shown Read", "Review", "", "seen unread clear badges",
       [this]() { widget_.mark_shown_read_now(); }},
      {"review.mark_folder_read", "Mark Folder Read (Recursive)", "Review", "",
       "seen unread folder directory recursive",
       [this]() { widget_.mark_folder_read_now(); }},
      {"review.toggle_unreviewed", "Toggle Unread Only Filter", "Review", "",
       "unreviewed new filter unread",
       [this]() { widget_.toggle_unreviewed_only(); }},
  };
}

std::vector<rp::dashboard::ShortcutHint> ReviewScreen::shortcuts() const {
  auto keys_of = [this](const char* id, const char* fallback) {
    if (!widget_.settings()) return std::string(fallback);
    const std::string keys =
        effective_shortcut_keys(widget_.settings()->value(shortcut_preference_key(id)), fallback);
    if (keys.empty()) return std::string("none");
    const auto parts = split_shortcut_keys(keys);
    std::string shown;
    for (const auto& part : parts) {
      if (!shown.empty()) shown += " / ";
      shown += part;
    }
    return shown;
  };
  return {
      {keys_of("review.keep", "k"), "Mark open item Keep and advance to next", "Triage", "review.keep"},
      {keys_of("review.maybe", "m"), "Mark open item Maybe and advance to next", "Triage", "review.maybe"},
      {keys_of("review.reject", "r"), "Mark open item Reject and advance to next", "Triage", "review.reject"},
      {"← / →", "Open previous / next item in grid", "Viewer"},
      {"f", "Toggle 100% / fit zoom", "Viewer"},
      {"+ / -", "Zoom in / zoom out", "Viewer"},
      {"0", "Reset zoom to fit", "Viewer"},
      {"Esc", "Leave a text field, then close the open item", "Viewer"},
      {"F5", "Reload the current review set", "Viewer"},
  };
}

}  // namespace rp::dashboard::review
