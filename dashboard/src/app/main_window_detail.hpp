// Internal helpers shared by the main_window*.cpp files.
#pragma once

#include "app/main_window.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QToolTip>
#include <QWidget>

#include <functional>
#include <utility>

namespace rp::dashboard {
namespace detail_main_window {

constexpr int kRoleScreenId = Qt::UserRole + 1;

class EscapeEventFilter final : public QObject {
 public:
  EscapeEventFilter(std::function<bool(QWidget*)> on_escape, QObject* parent)
      : QObject(parent), on_escape_(std::move(on_escape)) {
    if (QCoreApplication* app = QCoreApplication::instance()) {
      app->installEventFilter(this);
    }
  }

  ~EscapeEventFilter() override {
    if (QCoreApplication* app = QCoreApplication::instance()) {
      app->removeEventFilter(this);
    }
  }

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::KeyPress) {
      auto* ke = static_cast<QKeyEvent*>(event);
      if (ke->key() == Qt::Key_Escape && ke->modifiers() == Qt::NoModifier) {
        if (auto* w = qobject_cast<QWidget*>(watched)) {
          if (on_escape_ && on_escape_(w)) {
            ke->accept();
            return true;
          }
        }
      }
    }
    return false;
  }

 private:
  std::function<bool(QWidget*)> on_escape_;
};

// One line of status text. A long message or large text ends in "…" instead of widening the
// window; the tooltip has all of it.
class StatusLine final : public QLabel {
 public:
  using QLabel::QLabel;
  QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    style()->drawItemText(&painter, contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, palette(),
                          isEnabled(), shown(), foregroundRole());
  }
  bool event(QEvent* event) override {
    if (event->type() != QEvent::ToolTip) return QLabel::event(event);
    const bool cut = shown() != text().simplified();
    QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), cut ? text() : QString(), this);
    return true;
  }

 private:
  QString shown() const {
    return fontMetrics().elidedText(text().simplified(), Qt::ElideRight, contentsRect().width());
  }
};

}  // namespace detail_main_window
}  // namespace rp::dashboard
