#pragma once

// Qt 6 Widgets hands-on time log (#653): Cross types a day's hand and
// delegated minutes. Empty days stay blank.

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "time_log_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::time_log {

class TimeLogWidget : public QWidget {
  Q_OBJECT

 public:
  explicit TimeLogWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_report(const TimeLogReport& report);
  const TimeLogReport& report() const { return report_; }
  void show_day(const DayRecord& day);

  QLineEdit* date_edit() const { return date_edit_; }
  QLineEdit* hand_edit() const { return hand_edit_; }
  QLineEdit* delegated_edit() const { return delegated_edit_; }
  QLineEdit* note_edit() const { return note_edit_; }
  QTableWidget* days_table() const { return days_table_; }
  QLabel* status_label() const { return status_label_; }

 private:
  void build_ui();
  void render();
  void save_day();
  void clear_day();

  ApiClient* api_ = nullptr;
  TimeLogReport report_{};
  bool loaded_ = false;

  QLabel* disclaimer_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* status_label_ = nullptr;
  QLabel* totals_label_ = nullptr;
  QLineEdit* date_edit_ = nullptr;
  QLineEdit* hand_edit_ = nullptr;
  QLineEdit* delegated_edit_ = nullptr;
  QLineEdit* note_edit_ = nullptr;
  QTableWidget* days_table_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
};

class TimeLogScreen : public rp::dashboard::Screen {
 public:
  explicit TimeLogScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  TimeLogWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::time_log
