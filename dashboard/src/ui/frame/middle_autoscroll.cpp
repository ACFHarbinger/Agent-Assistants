#include "ui/frame/middle_autoscroll.hpp"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScrollBar>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cstdlib>

namespace rp::dashboard::common {
namespace {

constexpr int kDeadZone = 12;
constexpr int kTickMs = 16;

bool keeps_middle_button(const QWidget* widget) {
  for (const QWidget* walk = widget; walk; walk = walk->parentWidget()) {
    const QByteArray name = walk->metaObject()->className();
    if (name.contains("FigureCanvas2D") || name.contains("AtlasSceneViewport") ||
        name.contains("AtlasMapWidget") || name.contains("AtlasGraphWidget")) {
      return true;
    }
    if (qobject_cast<const QLineEdit*>(walk) || qobject_cast<const QTextEdit*>(walk) ||
        qobject_cast<const QPlainTextEdit*>(walk)) {
      return true;
    }
  }
  return false;
}

QAbstractScrollArea* scroll_area_for(QWidget* widget) {
  for (QWidget* walk = widget; walk; walk = walk->parentWidget()) {
    if (auto* area = qobject_cast<QAbstractScrollArea*>(walk)) return area;
  }
  return nullptr;
}

class MiddleAutoscroll final : public QObject {
 public:
  explicit MiddleAutoscroll(QObject* parent) : QObject(parent) {
    tick_.setInterval(kTickMs);
    connect(&tick_, &QTimer::timeout, this, [this]() { step(); });
  }

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::KeyPress && active_) {
      auto* key = static_cast<QKeyEvent*>(event);
      if (key->key() == Qt::Key_Escape) {
        stop();
        return true;
      }
    }
    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseMove &&
        event->type() != QEvent::MouseButtonRelease) {
      return QObject::eventFilter(watched, event);
    }
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (active_) {
      if (event->type() == QEvent::MouseButtonPress) {
        stop();
        return true;
      }
      if (event->type() == QEvent::MouseMove) {
        cursor_ = mouse->globalPosition().toPoint();
        return true;
      }
      return QObject::eventFilter(watched, event);
    }
    if (event->type() != QEvent::MouseButtonPress || mouse->button() != Qt::MiddleButton) {
      return QObject::eventFilter(watched, event);
    }
    auto* widget = qobject_cast<QWidget*>(watched);
    if (!widget) widget = QApplication::widgetAt(mouse->globalPosition().toPoint());
    if (!widget || keeps_middle_button(widget)) {
      return QObject::eventFilter(watched, event);
    }
    auto* area = scroll_area_for(widget);
    if (!area || (!area->verticalScrollBar()->isVisible() && !area->horizontalScrollBar()->isVisible())) {
      // A scroll area with nothing to scroll should not swallow the click.
      if (!area) return QObject::eventFilter(watched, event);
      if (area->verticalScrollBar()->maximum() <= 0 && area->horizontalScrollBar()->maximum() <= 0) {
        return QObject::eventFilter(watched, event);
      }
    }
    area_ = area;
    origin_ = mouse->globalPosition().toPoint();
    cursor_ = origin_;
    active_ = true;
    area_->viewport()->setCursor(Qt::SizeAllCursor);
    tick_.start();
    return true;
  }

 private:
  void step() {
    if (!active_ || !area_) {
      stop();
      return;
    }
    const QPoint delta = cursor_ - origin_;
    auto nudge = [](QScrollBar* bar, int distance) {
      if (!bar || bar->maximum() <= 0) return;
      const int mag = std::abs(distance);
      if (mag <= kDeadZone) return;
      const int step = (distance > 0 ? 1 : -1) * std::max(1, (mag - kDeadZone) / 4);
      bar->setValue(bar->value() + step);
    };
    nudge(area_->verticalScrollBar(), delta.y());
    nudge(area_->horizontalScrollBar(), delta.x());
  }

  void stop() {
    tick_.stop();
    if (area_ && area_->viewport()) area_->viewport()->unsetCursor();
    area_.clear();
    active_ = false;
  }

  QTimer tick_;
  QPointer<QAbstractScrollArea> area_;
  QPoint origin_;
  QPoint cursor_;
  bool active_ = false;
};

}  // namespace

void install_middle_autoscroll(QApplication& app) {
  app.installEventFilter(new MiddleAutoscroll(&app));
}

}  // namespace rp::dashboard::common
