// Internal helpers shared by the main_window*.cpp files.
#pragma once

#include "app/main_window.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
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

}  // namespace detail_main_window
}  // namespace rp::dashboard
