#pragma once

#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QWidget>

#include <string>
#include <vector>

#include "bench_review_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::bench_review {

class TrendChart;

class BenchReviewWidget : public QWidget {
  Q_OBJECT

 public:
  enum class Mode {
    Runs = 0,
    BugSpot = 1,
  };

  explicit BenchReviewWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();

  Mode mode() const;
  void set_mode(Mode mode);

  // Existing Run Benchmarks API
  void set_runs(const RunList& list);
  const RunList& runs() const { return runs_; }
  void set_trends(const TrendSeries& series);
  const TrendSeries& trends() const { return trends_; }
  void set_deltas(const DeltaTable& table);
  const DeltaTable& deltas() const { return deltas_; }
  QString selected_run() const;
  QString selected_base() const;
  QString selected_metric() const;

  // Bug-Spotting Drill API (HITL-DASH)
  int drill_count() const;
  QString current_drill_id() const;
  void select_drill(int index);
  void set_suspect_line(int line);
  int suspect_line() const;
  void set_diagnosis_text(const QString& text);
  QString diagnosis_text() const;
  bool lock_current_attempt();
  void reset_current_drill();
  bool is_reveal_visible() const;
  QString reveal_verdict_text() const;
  QString reveal_agent_text() const;
  QString reveal_yours_text() const;
  QString score_summary_text() const;
  DrillScore drill_score() const { return drill_session_.score(); }
  bool load_drills_from_json(const QString& json_text, QString* error_out = nullptr);
  bool load_drills_from_file(const QString& path, QString* error_out = nullptr);

 private:
  void build_ui();
  QWidget* build_runs_page();
  QWidget* build_bug_spot_page();

  void fill_run_table();
  void fill_trend_table();
  void fill_delta_table();
  void fill_sheet_list();
  void request_trends();
  void request_deltas();
  void request_sheets();
  void request_sheet(const QString& file);
  void on_run_selected();

  void populate_drill_combo();
  void render_current_drill();
  void render_diff_table(const BugSpotDrill& drill, const std::optional<DrillAttempt>& attempt);
  void update_selected_line_preview();
  void update_lock_button_state();
  void update_score_pill();
  void on_load_custom_json_clicked();
  void save_drill_state();
  void restore_drill_state();

  ApiClient* api_ = nullptr;
  RunList runs_{};
  TrendSeries trends_{};
  DeltaTable deltas_{};
  SheetList sheets_{};
  int in_flight_ = 0;

  QButtonGroup* mode_group_ = nullptr;
  QPushButton* runs_mode_btn_ = nullptr;
  QPushButton* drill_mode_btn_ = nullptr;
  QStackedWidget* mode_stack_ = nullptr;

  // Run Benchmarks page widgets
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QComboBox* metric_ = nullptr;
  QComboBox* base_ = nullptr;
  QTableWidget* run_table_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  TrendChart* chart_ = nullptr;
  QTableWidget* trend_table_ = nullptr;
  QTableWidget* delta_table_ = nullptr;
  QListWidget* sheet_list_ = nullptr;
  QLabel* sheet_view_ = nullptr;

  // Bug-Spotting Drill page widgets
  BugSpotSession drill_session_{};
  std::vector<DiffLine> current_diff_lines_{};
  QComboBox* drill_combo_ = nullptr;
  QLabel* score_pill_ = nullptr;
  QLabel* drill_title_label_ = nullptr;
  QLabel* drill_meta_label_ = nullptr;
  QLabel* drill_summary_label_ = nullptr;
  QLabel* drill_load_status_ = nullptr;
  QTableWidget* diff_table_ = nullptr;
  QSplitter* drill_split_ = nullptr;
  QSpinBox* suspect_line_spin_ = nullptr;
  QLabel* suspect_preview_label_ = nullptr;
  QPlainTextEdit* diagnosis_edit_ = nullptr;
  QLabel* attempt_hint_label_ = nullptr;
  QPushButton* lock_btn_ = nullptr;
  QPushButton* reset_btn_ = nullptr;
  QPushButton* next_btn_ = nullptr;
  QLabel* reveal_status_pill_ = nullptr;
  QLabel* reveal_locked_notice_ = nullptr;
  QWidget* reveal_compare_row_ = nullptr;
  QLabel* reveal_yours_label_ = nullptr;
  QLabel* reveal_agent_label_ = nullptr;
};

class BenchReviewScreen : public rp::dashboard::Screen {
 public:
  explicit BenchReviewScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  BenchReviewWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::bench_review
