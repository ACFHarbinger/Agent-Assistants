#pragma once

#include <QWidget>

#include <functional>
#include <string>

#include "core/screen.h"
#include "screens/today/today_core.hpp"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QWidget;

namespace rp::dashboard {
class ApiClient;
namespace common {
class ScreenStatusStrip;
}
}  // namespace rp::dashboard

namespace rp::dashboard::today {

class TodayWidget final : public QWidget {
  Q_OBJECT
 public:
  explicit TodayWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void apply_today(const TodayState& state);

  const TodayState& state() const { return state_; }
  QLabel* day_label() const { return day_label_; }
  QLineEdit* inbox_edit() const { return inbox_edit_; }
  QListWidget* inbox_list() const { return inbox_list_; }
  QListWidget* task_list() const { return task_list_; }
  QListWidget* card_list() const { return card_list_; }
  QCheckBox* habit_box(const std::string& id) const;
  QLabel* card_front() const { return card_front_; }
  QPushButton* show_front_btn() const { return show_front_btn_; }
  QLabel* week_label() const { return week_label_; }
  QTableWidget* week_table() const { return week_table_; }
  QLabel* hours_label() const { return hours_label_; }
  QTableWidget* hours_table() const { return hours_table_; }

  void capture_inbox_local(const std::string& title);
  void set_habit_local(const std::string& id, bool done);
  void reveal_card_front();

 private:
  void build_ui();
  void rebuild_habits();
  void rebuild_week();
  void rebuild_hours();
  void rebuild_lists();
  void show_selected_card();
  void post(const std::string& path, const std::string& body);
  void show_status(const QString& text, const char* tone = "muted");

  ApiClient* api_ = nullptr;
  TodayState state_;
  int selected_card_ = -1;
  bool front_revealed_ = false;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLabel* day_label_ = nullptr;
  QLabel* status_label_ = nullptr;
  QWidget* habits_box_ = nullptr;
  QLabel* week_label_ = nullptr;
  QTableWidget* week_table_ = nullptr;
  QLabel* hours_label_ = nullptr;
  QTableWidget* hours_table_ = nullptr;
  QLineEdit* inbox_edit_ = nullptr;
  QPushButton* inbox_btn_ = nullptr;
  QListWidget* inbox_list_ = nullptr;
  QListWidget* task_list_ = nullptr;
  QPushButton* task_done_btn_ = nullptr;
  QListWidget* card_list_ = nullptr;
  QLabel* card_front_ = nullptr;
  QLabel* card_back_ = nullptr;
  QPushButton* show_front_btn_ = nullptr;
  QPushButton* show_back_btn_ = nullptr;
  QPushButton* drill_fail_btn_ = nullptr;
  QPushButton* grade_hard_btn_ = nullptr;
  QPushButton* grade_good_btn_ = nullptr;
  QPushButton* grade_easy_btn_ = nullptr;
  QPushButton* grade_again_btn_ = nullptr;
};

class TodayScreen final : public Screen {
 public:
  explicit TodayScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override {
    return {"today", "Today", "Today",
            "Habits, inbox, due tasks and recall cards for the current Lisbon day"};
  }
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override;
  void on_activated(const NavigationRequest& request) override;
  std::vector<ScreenCommand> commands() override;

 private:
  TodayWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::today
