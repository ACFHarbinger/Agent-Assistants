#pragma once

// Qt 6 "Overview" screen (id "ca-overview", lane S2): the React Work -> Dashboard view.
// Three tabs: Overview (KPIs, collaboration counts, recent tasks, agent roster), Timeline
// (one task's events) and Activity (tasks, sessions and workspaces with their files and
// commands). Everything comes from CA control through a CaTransport.

#include <QComboBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QWidget>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/screen.h"
#include "screens/ca_overview/ca_common.hpp"
#include "screens/ca_overview/ca_overview_core.hpp"
#include "ui/charts/hub_charts.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::ca_overview_ops {

class ApiTransport;

class CaOverviewWidget : public QWidget {
  Q_OBJECT

 public:
  // With `transport` (tests) the widget uses it; otherwise it sends through the ApiClient
  // given to set_api().
  explicit CaOverviewWidget(QWidget* parent = nullptr, CaTransport* transport = nullptr);
  ~CaOverviewWidget() override;

  void set_api(rp::dashboard::ApiClient* api);
  // Seconds since the epoch for the activity "since" filter (tests pin it).
  void set_clock(std::function<int64_t()> now) { now_ = std::move(now); }

  void refresh();            // the active tab
  void refresh_overview();   // agents, metrics, tasks, send counts, pending wakes
  void refresh_activity();   // GET /ca/activity with the current filters
  void show_timeline(const std::string& task_id);  // GET /ca/activity/timeline
  void select_tab(const std::string& id);          // overview, timeline, activity

  // Updates the clickable "Waiting on Cross" KPI counter card on Overview,
  // including the oldest waiting question's age in minutes (-1 if unknown).
  void set_waiting_questions_count(int count, int64_t oldest_age_minutes = -1);
  int waiting_questions_count() const { return waiting_questions_count_; }
  int64_t oldest_waiting_question_age_minutes() const { return oldest_waiting_age_minutes_; }
  void set_reduced_motion(bool reduced);
  bool reduced_motion() const { return reduced_motion_; }

  // Introspection for the offscreen GUI smoke test.
  QTabWidget* tabs() const { return tabs_; }
  QLabel* error_label() const { return error_label_; }
  QLabel* updated_label() const { return updated_label_; }
  const std::vector<QLabel*>& kpi_values() const { return kpi_values_; }
  QPushButton* waiting_questions_card() const { return waiting_questions_btn_; }
  QLabel* waiting_questions_age_label() const { return waiting_questions_age_label_; }
  rp::dashboard::ui::OrionConstellationWidget* orion_chart() const { return orion_chart_; }
  rp::dashboard::ui::HandoffRibbonWidget* ribbon_chart() const { return ribbon_chart_; }
  rp::dashboard::ui::MirroredThroughputWidget* throughput_chart() const { return throughput_chart_; }
  rp::dashboard::ui::DotMatrixHeatmapWidget* heatmap_chart() const { return heatmap_chart_; }
  rp::dashboard::ui::ActivityScrubberWidget* activity_scrubber() const { return activity_scrubber_; }
  QTableWidget* collaboration_table() const { return collab_table_; }
  QTableWidget* recent_tasks_table() const { return recent_table_; }
  QTableWidget* roster_table() const { return roster_table_; }
  QComboBox* timeline_task_box() const { return timeline_task_box_; }
  QLabel* timeline_header() const { return timeline_header_; }
  QTableWidget* timeline_table() const { return timeline_table_; }
  QPlainTextEdit* timeline_detail() const { return timeline_detail_; }
  QComboBox* activity_agent_box() const { return activity_agent_box_; }
  QComboBox* activity_kind_box() const { return activity_kind_box_; }
  QComboBox* activity_range_box() const { return activity_range_box_; }
  QTreeWidget* activity_tree() const { return activity_tree_; }
  QLabel* activity_note() const { return activity_note_; }

 signals:
  void open_questions_requested();
  void agent_selected(const QString& agent_id);
  void timeline_drawer_requested(const QString& focus_id, const QString& title,
                                 const QString& summary, const QString& provenance_tag);

 private:
  void build_ui();
  QWidget* build_overview_tab();
  QWidget* build_timeline_tab();
  QWidget* build_activity_tab();
  void show_error(const std::string& text);
  void show_overview(const OverviewModel& model);
  void update_hub_visuals(const OverviewModel& model);
  void rebuild_scrubber_events();
  void select_agent_in_roster(const QString& agent_id);
  void filter_activity_by_agent(const QString& agent_id);
  void fill_task_box();
  void fill_agent_box();
  void show_timeline_model(const TaskTimeline& timeline);
  void show_activity(const std::vector<ActivityItem>& items);

  std::unique_ptr<ApiTransport> own_transport_;
  CaTransport* transport_ = nullptr;
  std::function<int64_t()> now_;

  // The overview batch: replies of the five GETs, applied when the last one lands.
  struct Batch;
  std::shared_ptr<Batch> batch_;
  int activity_generation_ = 0;
  int timeline_generation_ = 0;

  std::vector<AgentRow> agents_;
  std::vector<TaskRow> tasks_;
  std::vector<TimelineEvent> timeline_events_;
  std::string pending_timeline_task_;
  int waiting_questions_count_ = 0;
  int64_t oldest_waiting_age_minutes_ = -1;
  bool reduced_motion_ = false;
  SendCounts last_sends_{};
  int64_t last_pending_wakes_ = -1;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* updated_label_ = nullptr;
  QPushButton* refresh_btn_ = nullptr;
  QTabWidget* tabs_ = nullptr;

  std::vector<QLabel*> kpi_values_;
  std::vector<QLabel*> kpi_titles_;
  std::vector<QLabel*> kpi_captions_;
  QPushButton* waiting_questions_btn_ = nullptr;
  QLabel* waiting_questions_value_ = nullptr;
  QLabel* waiting_questions_age_label_ = nullptr;
  QLabel* waiting_questions_caption_ = nullptr;
  rp::dashboard::ui::OrionConstellationWidget* orion_chart_ = nullptr;
  rp::dashboard::ui::HandoffRibbonWidget* ribbon_chart_ = nullptr;
  rp::dashboard::ui::MirroredThroughputWidget* throughput_chart_ = nullptr;
  rp::dashboard::ui::DotMatrixHeatmapWidget* heatmap_chart_ = nullptr;
  rp::dashboard::ui::ActivityScrubberWidget* activity_scrubber_ = nullptr;
  QTableWidget* collab_table_ = nullptr;
  QLabel* status_summary_ = nullptr;
  QTableWidget* recent_table_ = nullptr;
  QTableWidget* roster_table_ = nullptr;

  QComboBox* timeline_task_box_ = nullptr;
  QLabel* timeline_header_ = nullptr;
  QTableWidget* timeline_table_ = nullptr;
  QPlainTextEdit* timeline_detail_ = nullptr;

  QComboBox* activity_agent_box_ = nullptr;
  QComboBox* activity_kind_box_ = nullptr;
  QComboBox* activity_range_box_ = nullptr;
  QTreeWidget* activity_tree_ = nullptr;
  QLabel* activity_note_ = nullptr;
  bool activity_loaded_ = false;
};

class CaOverviewScreen : public rp::dashboard::Screen {
 public:
  explicit CaOverviewScreen(QWidget* parent, CaTransport* transport = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  // Params: tab=overview|timeline|activity, task_id=<id> (opens the timeline).
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  std::vector<rp::dashboard::ScreenCommand> commands() override;

  void set_waiting_questions_count(int count, int64_t oldest_age_minutes = -1) {
    if (widget_) widget_->set_waiting_questions_count(count, oldest_age_minutes);
  }
  void set_reduced_motion(bool reduced) {
    if (widget_) widget_->set_reduced_motion(reduced);
  }
  CaOverviewWidget* overview_widget() const { return widget_; }

 private:
  CaOverviewWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::ca_overview_ops
