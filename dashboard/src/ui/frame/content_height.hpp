#pragma once

// Keeps a widget at least as tall as what is on it needs at the width it has.
//
// Rows that wrap and labels that wrap need more height when they get narrower. Qt asks for it only
// where every parent does; a splitter, a scroll area or a button with a layout does not, and then
// the rows lie over each other. Header-only Qt.

#include <QEvent>
#include <QLayout>
#include <QObject>
#include <QWidget>

#include <algorithm>

namespace rp::dashboard::ui {

class ContentHeight final : public QObject {
 public:
  // `at_least` is the height it has when what is on it needs less.
  explicit ContentHeight(QWidget* widget, int at_least = 0) : QObject(widget), widget_(widget), at_least_(at_least) {
    widget->installEventFilter(this);
    fit();
  }

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    // LayoutRequest is what a change of text, theme or density ends in.
    if (watched == widget_ && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)) fit();
    return QObject::eventFilter(watched, event);
  }

 private:
  void fit() {
    const QLayout* layout = widget_->layout();
    if (!layout) return;
    const int height = std::max({at_least_, layout->minimumSize().height(), layout->minimumHeightForWidth(widget_->width())});
    if (widget_->minimumHeight() != height) widget_->setMinimumHeight(height);
  }

  QWidget* widget_;
  int at_least_;
};

}  // namespace rp::dashboard::ui
