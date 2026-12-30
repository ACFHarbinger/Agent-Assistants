#pragma once

#include <QProcess>
#include <QWidget>

#include <functional>
#include <string>

#include "core/contact_sheet_triage.hpp"
#include "core/screen.h"
#include "model.hpp"

class QComboBox;
class QEvent;
class QKeyEvent;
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
  void set_source_folder(const QString& path);
  void set_compare_folder(const QString& path);
  QString source_folder() const;
  QString compare_folder() const;
  void set_review(Review review);
  void set_status_handler(std::function<void(const std::string&)> cb) {
    status_cb_ = std::move(cb);
  }
  void set_keepers_handoff_handler(
      std::function<void(const std::string& target_screen, const std::string& manifest_json)> cb) {
    handoff_cb_ = std::move(cb);
  }
  // Builds a canonical rp.selection_manifest.v1 payload from unique keeper paths (#599).
  std::string build_keepers_manifest_json(std::string* error = nullptr) const;
  bool send_keepers_to(const std::string& target_screen);
  rp::dashboard::ContactSheetTriage& triage() { return triage_; }

 protected:
  void keyPressEvent(QKeyEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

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
  QPushButton* send_stitch_ = nullptr;
  QPushButton* send_dataset_ = nullptr;
  QComboBox* groups_;
  QListWidget* pairs_;
  QListWidget* hints_;
  QLabel* hints_note_;
  Comparison* comparison_;
  Review review_;
  rp::dashboard::ContactSheetTriage triage_;
  std::function<void(const std::string&)> status_cb_;
  std::function<void(const std::string&, const std::string&)> handoff_cb_;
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
  void attach(const ScreenContext& ctx) override;
  void on_activated(const NavigationRequest& request) override;
  bool can_close() override { return !widget_->moving(); }
  std::vector<ShortcutHint> shortcuts() const override;

 private:
  DeduplicatorWidget* widget_;
  ScreenContext ctx_{};
};

}  // namespace rp::dashboard::deduplicator
