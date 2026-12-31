#pragma once

// HITL practice drills (#650): Cross writes Lean proofs, optimization models
// and routes. The screen submits the attempt and shows the checker verdict.
// It never fills the editor with a solution.

#include <QComboBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

#include "practice_drills_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::practice_drills {

class PracticeDrillsWidget : public QWidget {
  Q_OBJECT

 public:
  explicit PracticeDrillsWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_drills(const DrillList& list);
  void apply_check_result(const CheckResult& result);

  QPlainTextEdit* attempt_edit() const { return attempt_; }
  QLabel* result_label() const { return result_; }
  const DrillList& drills() const { return drills_; }

 private:
  void build_ui();
  void show_selected();
  void submit_attempt();

  ApiClient* api_ = nullptr;
  DrillList drills_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QComboBox* drill_box_ = nullptr;
  QLabel* prompt_ = nullptr;
  QPlainTextEdit* attempt_ = nullptr;
  QPushButton* submit_ = nullptr;
  QLabel* result_ = nullptr;
  QLabel* error_label_ = nullptr;
};

class PracticeDrillsScreen : public rp::dashboard::Screen {
 public:
  explicit PracticeDrillsScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  PracticeDrillsWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::practice_drills
