#pragma once

#include <QProcess>
#include <QWidget>

#include "core/screen.h"
#include "model.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QProgressBar;
class QVBoxLayout;

namespace rp::dashboard::deduplicator {
class Comparison;

class DeduplicatorWidget final : public QWidget {
 public:
  explicit DeduplicatorWidget(QWidget* parent = nullptr, bool modal = false);
  bool busy() const { return running_; }
  bool moving() const { return busy() && moving_; }

 private:
  QLineEdit* folderRow(QVBoxLayout* layout, const char* name, const QString& hint, bool extra);
  void clearReview();
  void populate();
  void chooseAll(bool enabled);
  void updateButtons();
  void run(bool apply);
  void readProgress();
  void finish(const QString& message);
  bool confirm();

  QWidget* form_ = new QWidget(this);
  QLineEdit* folder_;
  QLineEdit* against_;
  QListWidget* extra_;
  QLabel* status_;
  QPushButton* scan_;
  QPushButton* move_;
  QPushButton* all_;
  QPushButton* clear_;
  QComboBox* groups_;
  QListWidget* pairs_;
  Comparison* comparison_;
  Review review_;
  bool modal_, moving_ = false, cancelled_ = false;
  bool running_ = false;
  int selected_ = 0;
  QPushButton* cancel_;
  QProgressBar* progress_;
  QByteArray pending_, errors_;
  QProcess worker_;
};

class DeduplicatorScreen final : public Screen {
 public:
  explicit DeduplicatorScreen(QWidget* parent) : widget_(new DeduplicatorWidget(parent)) {}
  ScreenDescriptor descriptor() const override {
    return {"deduplicator", "Deduplicator", "Dataset & Models", "Review duplicate images"};
  }
  QWidget* widget() override { return widget_; }
  bool can_close() override { return !widget_->moving(); }

 private:
  DeduplicatorWidget* widget_;
};

}  // namespace rp::dashboard::deduplicator
