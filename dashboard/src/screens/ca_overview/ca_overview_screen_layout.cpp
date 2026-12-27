// ca-overview: the overview, timeline and activity tab layouts.

#include "ca_overview_screen.hpp"

#include <algorithm>
#include <array>
#include <unordered_map>

#include <QDateTime>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

#include "screens/ca_overview/ca_api_transport.hpp"
#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_overview/ca_widgets.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::ca_overview_ops {

void CaOverviewWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);

  auto* header = new QHBoxLayout();
  auto* title_col = new QVBoxLayout();
  title_col->addWidget(card_title(this, QStringLiteral("Work dashboard")));
  title_col->addWidget(muted_label(this, QStringLiteral(
      "Local cumulative usage from CA control. Token counts are whitespace estimates.")));
  header->addLayout(title_col, 1);
  updated_label_ = muted_label(this, QString());
  updated_label_->setObjectName("caOverviewUpdated");
  updated_label_->setWordWrap(false);
  header->addWidget(updated_label_);
  refresh_btn_ = new QPushButton(QStringLiteral("Refresh"), this);
  refresh_btn_->setObjectName("caOverviewRefresh");
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  header->addWidget(refresh_btn_);
  layout->addLayout(header);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh(); });
  layout->addWidget(status_strip_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName("caOverviewError");
  error_label_->setWordWrap(true);
  error_label_->hide();
  layout->addWidget(error_label_);

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("caOverviewTabs");
  tabs_->addTab(build_overview_tab(), QStringLiteral("Overview"));
  tabs_->addTab(build_timeline_tab(), QStringLiteral("Task timeline"));
  tabs_->addTab(build_activity_tab(), QStringLiteral("Activity"));
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
    if (index == 2 && !activity_loaded_) refresh_activity();
  });
  layout->addWidget(tabs_, 1);
}

QWidget* CaOverviewWidget::build_overview_tab() {
  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  auto* page = new QWidget(scroll);
  auto* layout = new QVBoxLayout(page);

  auto* kpi_row = new QHBoxLayout();
  for (int i = 0; i < 4; ++i) {
    auto* card = new QFrame(page);
    card->setObjectName("statCard");
    card->setProperty("card", true);
    card->setFrameShape(QFrame::StyledPanel);
    auto* card_layout = new QVBoxLayout(card);
    auto* title = new QLabel(card);
    title->setObjectName("statCaption");
    auto* value = new QLabel(QStringLiteral("-"), card);
    value->setObjectName("statValue");
    QFont f = value->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.6);
    value->setFont(f);
    auto* caption = new QLabel(card);
    caption->setObjectName("statSub");
    caption->setWordWrap(true);
    card_layout->addWidget(title);
    card_layout->addWidget(value);
    card_layout->addWidget(caption);
    kpi_titles_.push_back(title);
    kpi_values_.push_back(value);
    kpi_captions_.push_back(caption);
    kpi_row->addWidget(card, 1);
  }

  // Clickable "Waiting on Cross" KPI counter card styled consistently with task-assignment highlights.
  waiting_questions_btn_ = new QPushButton(page);
  waiting_questions_btn_->setObjectName("caOverviewWaitingCrossCard");
  waiting_questions_btn_->setProperty("card", true);
  waiting_questions_btn_->setCursor(Qt::PointingHandCursor);
  waiting_questions_btn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  waiting_questions_btn_->setToolTip(QStringLiteral("Open questions waiting for Overseer Cross"));
  auto* wq_layout = new QVBoxLayout(waiting_questions_btn_);
  ui::theme_gaps(waiting_questions_btn_, wq_layout, nullptr, {"space_xl", "space_lg"});
  auto* wq_title = new QLabel(QStringLiteral("Waiting on Cross"), waiting_questions_btn_);
  wq_title->setObjectName("statCaption");
  wq_title->setAttribute(Qt::WA_TransparentForMouseEvents);
  waiting_questions_value_ = new QLabel(QStringLiteral("0"), waiting_questions_btn_);
  waiting_questions_value_->setObjectName("statValue");
  waiting_questions_value_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont wf = waiting_questions_value_->font();
  wf.setBold(true);
  wf.setPointSizeF(wf.pointSizeF() * 1.6);
  waiting_questions_value_->setFont(wf);
  waiting_questions_age_label_ = new QLabel(waiting_questions_btn_);
  waiting_questions_age_label_->setObjectName("caOverviewWaitingCrossAge");
  waiting_questions_age_label_->setAttribute(Qt::WA_TransparentForMouseEvents);
  QFont af = waiting_questions_age_label_->font();
  af.setBold(true);
  af.setPointSizeF(std::max(8.0, af.pointSizeF() * 0.88));
  waiting_questions_age_label_->setFont(af);
  waiting_questions_age_label_->hide();
  waiting_questions_caption_ = new QLabel(QStringLiteral("All caught up"), waiting_questions_btn_);
  waiting_questions_caption_->setObjectName("statSub");
  waiting_questions_caption_->setWordWrap(true);
  waiting_questions_caption_->setAttribute(Qt::WA_TransparentForMouseEvents);
  wq_layout->addWidget(wq_title);
  auto* wq_val_row = new QHBoxLayout();
  ui::theme_gaps(waiting_questions_btn_, wq_val_row, "space_md", {"0"});
  wq_val_row->addWidget(waiting_questions_value_);
  wq_val_row->addWidget(waiting_questions_age_label_, 0, Qt::AlignVCenter);
  wq_val_row->addStretch(1);
  wq_layout->addLayout(wq_val_row);
  wq_layout->addWidget(waiting_questions_caption_);
  connect(waiting_questions_btn_, &QPushButton::clicked, this,
          &CaOverviewWidget::open_questions_requested);
  kpi_row->addWidget(waiting_questions_btn_, 1);
  set_waiting_questions_count(0, -1);
  layout->addLayout(kpi_row);

  // Hub Visuals: Orion Constellation, Handoff Ribbon Flow (#383), Mirrored Throughput Bars,
  // 24h x Agents Dot-Matrix Heatmap, and Activity Replay Scrubber.
  QVBoxLayout* visuals_layout = nullptr;
  auto* visuals_card = make_card(page, QStringLiteral("Hub Visuals"), &visuals_layout);
  visuals_card->setObjectName("caOverviewHubVisuals");
  visuals_card->setProperty("card", true);
  visuals_layout->addWidget(muted_label(visuals_card, QStringLiteral(
      "Live Hub telemetry from already-fetched overview data (24h default). Left-click any node, "
      "ribbon, or bar to open the D1 Timeline drawer and highlight the roster; right-click to "
      "filter Activity.")));

  auto* orion_row = new QHBoxLayout();
  ui::theme_gaps(visuals_card, orion_row, "space_lg");
  orion_chart_ = new rp::dashboard::ui::OrionConstellationWidget(visuals_card);
  orion_chart_->setObjectName("caOverviewOrionConstellation");
  ribbon_chart_ = new rp::dashboard::ui::HandoffRibbonWidget(visuals_card);
  ribbon_chart_->setObjectName("caOverviewHandoffRibbon");
  orion_row->addWidget(orion_chart_, 1);
  orion_row->addWidget(ribbon_chart_, 1);
  visuals_layout->addLayout(orion_row);

  auto* charts_row = new QHBoxLayout();
  ui::theme_gaps(visuals_card, charts_row, "space_lg");
  throughput_chart_ = new rp::dashboard::ui::MirroredThroughputWidget(visuals_card);
  throughput_chart_->setObjectName("caOverviewThroughputChart");
  heatmap_chart_ = new rp::dashboard::ui::DotMatrixHeatmapWidget(visuals_card);
  heatmap_chart_->setObjectName("caOverviewHeatmapChart");
  charts_row->addWidget(throughput_chart_, 1);
  charts_row->addWidget(heatmap_chart_, 1);
  visuals_layout->addLayout(charts_row);

  activity_scrubber_ = new rp::dashboard::ui::ActivityScrubberWidget(visuals_card);
  activity_scrubber_->setObjectName("caOverviewActivityScrubber");
  visuals_layout->addWidget(activity_scrubber_);

  auto emit_agent_drawer = [this](const QString& agent_id, const QString& source_view,
                                  rp::dashboard::ui::Provenance prov) {
    QString title = agent_id;
    QString summary = QStringLiteral("Source: %1\nAgent ID: %2\nWindow: %3")
                          .arg(source_view, agent_id,
                               activity_scrubber_ ? activity_scrubber_->current_window()
                                                  : QStringLiteral("24h"));
    for (const auto& a : agents_) {
      if (qs(a.id) == agent_id) {
        if (!a.display_name.empty()) title = qs(a.display_name);
        if (!a.oversight_role.empty()) {
          summary += QStringLiteral("\nRole: %1").arg(qs(a.oversight_role));
        }
        break;
      }
    }
    emit timeline_drawer_requested(agent_id, title, summary,
                                   rp::dashboard::ui::provenance_label(prov));
  };

  connect(orion_chart_, &rp::dashboard::ui::OrionConstellationWidget::agent_clicked, this,
          &CaOverviewWidget::select_agent_in_roster);
  connect(orion_chart_, &rp::dashboard::ui::OrionConstellationWidget::agent_filter_requested, this,
          &CaOverviewWidget::filter_activity_by_agent);
  connect(orion_chart_, &rp::dashboard::ui::OrionConstellationWidget::timeline_drawer_requested,
          this, [this](const QString& id, const QString& title, const QString& summary,
                       rp::dashboard::ui::Provenance prov) {
            emit timeline_drawer_requested(id, title, summary,
                                           rp::dashboard::ui::provenance_label(prov));
          });

  connect(ribbon_chart_, &rp::dashboard::ui::HandoffRibbonWidget::agent_clicked, this,
          &CaOverviewWidget::select_agent_in_roster);
  connect(ribbon_chart_, &rp::dashboard::ui::HandoffRibbonWidget::agent_filter_requested, this,
          &CaOverviewWidget::filter_activity_by_agent);
  connect(ribbon_chart_, &rp::dashboard::ui::HandoffRibbonWidget::timeline_drawer_requested,
          this, [this](const QString& id, const QString& title, const QString& summary,
                       rp::dashboard::ui::Provenance prov) {
            emit timeline_drawer_requested(id, title, summary,
                                           rp::dashboard::ui::provenance_label(prov));
          });

  connect(throughput_chart_, &rp::dashboard::ui::MirroredThroughputWidget::agent_clicked, this,
          [this, emit_agent_drawer](const QString& agent_id) {
            select_agent_in_roster(agent_id);
            emit_agent_drawer(agent_id, QStringLiteral("Mirrored Throughput"),
                              rp::dashboard::ui::Provenance::Measured);
          });
  connect(throughput_chart_, &rp::dashboard::ui::MirroredThroughputWidget::agent_filter_requested, this,
          &CaOverviewWidget::filter_activity_by_agent);
  connect(heatmap_chart_, &rp::dashboard::ui::DotMatrixHeatmapWidget::agent_clicked, this,
          [this, emit_agent_drawer](const QString& agent_id) {
            select_agent_in_roster(agent_id);
            emit_agent_drawer(agent_id, QStringLiteral("24h Activity Heatmap"),
                              rp::dashboard::ui::Provenance::Estimated);
          });
  connect(heatmap_chart_, &rp::dashboard::ui::DotMatrixHeatmapWidget::agent_filter_requested, this,
          &CaOverviewWidget::filter_activity_by_agent);
  connect(activity_scrubber_, &rp::dashboard::ui::ActivityScrubberWidget::window_changed, this,
          [this](const QString& win) {
            if (orion_chart_) orion_chart_->set_window_label(win);
            if (ribbon_chart_) ribbon_chart_->set_window_label(win);
            if (throughput_chart_) throughput_chart_->set_window_label(win);
            if (heatmap_chart_) heatmap_chart_->set_window_label(win);
            rebuild_scrubber_events();
          });
  layout->addWidget(visuals_card);

  auto* middle = new QHBoxLayout();
  QVBoxLayout* collab_layout = nullptr;
  auto* collab_card = make_card(page, QStringLiteral("Collaboration overview"), &collab_layout);
  collab_layout->addWidget(muted_label(collab_card, QStringLiteral(
      "Accepted tagged sends (tasks, wakes, goals) and the workflow tasks control lists.")));
  collab_table_ = make_table(collab_card, {QStringLiteral("Item"), QStringLiteral("Count")},
                             "caOverviewCollab");
  collab_table_->setMinimumHeight(170);
  collab_layout->addWidget(collab_table_);
  status_summary_ = muted_label(collab_card, QString());
  status_summary_->setObjectName("caOverviewStatusSummary");
  collab_layout->addWidget(status_summary_);
  middle->addWidget(collab_card, 2);

  QVBoxLayout* recent_layout = nullptr;
  auto* recent_card = make_card(page, QStringLiteral("Recent workflow tasks"), &recent_layout);
  recent_layout->addWidget(muted_label(recent_card, QStringLiteral(
      "The five most recently updated tasks. Double-click one to open its timeline.")));
  recent_table_ = make_table(recent_card, {QStringLiteral("Status"), QStringLiteral("Updated"),
                                           QStringLiteral("Title")},
                             "caOverviewRecent");
  recent_table_->setMinimumHeight(170);
  connect(recent_table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
    auto* item = recent_table_->item(row, 2);
    if (!item) return;
    select_tab("timeline");
    show_timeline(item->data(Qt::UserRole).toString().toStdString());
  });
  recent_layout->addWidget(recent_table_);
  middle->addWidget(recent_card, 3);
  layout->addLayout(middle);

  QVBoxLayout* roster_layout = nullptr;
  auto* roster_card = make_card(page, QStringLiteral("Agent roster"), &roster_layout);
  roster_layout->addWidget(muted_label(roster_card, QStringLiteral(
      "Every registered agent with its cumulative metrics. \"Team\" marks agents enrolled on "
      "the team.")));
  roster_table_ = make_table(roster_card,
                             {QStringLiteral("Agent"), QStringLiteral("Id"), QStringLiteral("Oversight"),
                              QStringLiteral("Team"), QStringLiteral("Provider calls"),
                              QStringLiteral("Lines"), QStringLiteral("Tokens (est.)"),
                              QStringLiteral("Cached"), QStringLiteral("Updated")},
                             "caOverviewRoster");
  roster_table_->setMinimumHeight(220);
  roster_layout->addWidget(roster_table_);
  layout->addWidget(roster_card, 1);

  scroll->setWidget(page);
  return scroll;
}

QWidget* CaOverviewWidget::build_timeline_tab() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  row->addWidget(new QLabel(QStringLiteral("Task:"), page));
  timeline_task_box_ = new QComboBox(page);
  timeline_task_box_->setObjectName("caOverviewTimelineTask");
  timeline_task_box_->setMinimumContentsLength(40);
  timeline_task_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  connect(timeline_task_box_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
    const QString id = timeline_task_box_->itemData(index).toString();
    if (!id.isEmpty()) show_timeline(id.toStdString());
  });
  row->addWidget(timeline_task_box_, 1);
  auto* reload = new QPushButton(QStringLiteral("Load timeline"), page);
  reload->setObjectName("caOverviewTimelineLoad");
  connect(reload, &QPushButton::clicked, this, [this] {
    const QString id = timeline_task_box_->currentData().toString();
    if (!id.isEmpty()) show_timeline(id.toStdString());
  });
  row->addWidget(reload);
  layout->addLayout(row);

  timeline_header_ = new QLabel(QStringLiteral("Pick a task to see its events."), page);
  timeline_header_->setObjectName("caOverviewTimelineHeader");
  timeline_header_->setWordWrap(true);
  layout->addWidget(timeline_header_);

  auto* split = new QSplitter(Qt::Vertical, page);
  timeline_table_ = make_table(split,
                               {QStringLiteral("Time"), QStringLiteral("Event"), QStringLiteral("Step"),
                                QStringLiteral("Actor"), QStringLiteral("Target"),
                                QStringLiteral("Status"), QStringLiteral("Summary")},
                               "caOverviewTimelineTable");
  connect(timeline_table_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
    if (row >= 0 && row < static_cast<int>(timeline_events_.size())) {
      timeline_detail_->setPlainText(qs(timeline_events_[static_cast<size_t>(row)].detail));
    }
  });
  timeline_detail_ = new QPlainTextEdit(split);
  timeline_detail_->setObjectName("caOverviewTimelineDetail");
  timeline_detail_->setReadOnly(true);
  timeline_detail_->setPlaceholderText(QStringLiteral("Select an event to read its detail."));
  split->addWidget(timeline_table_);
  split->addWidget(timeline_detail_);
  split->setStretchFactor(0, 3);
  split->setStretchFactor(1, 1);
  layout->addWidget(split, 1);
  return page;
}

QWidget* CaOverviewWidget::build_activity_tab() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  row->addWidget(new QLabel(QStringLiteral("Agent:"), page));
  activity_agent_box_ = new QComboBox(page);
  activity_agent_box_->setObjectName("caOverviewActivityAgent");
  activity_agent_box_->addItem(QStringLiteral("All agents"), QString());
  row->addWidget(activity_agent_box_);
  row->addWidget(new QLabel(QStringLiteral("Kind:"), page));
  activity_kind_box_ = new QComboBox(page);
  activity_kind_box_->setObjectName("caOverviewActivityKind");
  for (const auto& kind : activity_kinds()) activity_kind_box_->addItem(qs(kind), qs(kind));
  row->addWidget(activity_kind_box_);
  row->addWidget(new QLabel(QStringLiteral("Range:"), page));
  activity_range_box_ = new QComboBox(page);
  activity_range_box_->setObjectName("caOverviewActivityRange");
  for (const auto& [id, label] : activity_ranges()) activity_range_box_->addItem(qs(label), qs(id));
  row->addWidget(activity_range_box_);
  row->addStretch(1);
  auto* load = new QPushButton(QStringLiteral("Load activity"), page);
  load->setObjectName("caOverviewActivityLoad");
  connect(load, &QPushButton::clicked, this, [this] { refresh_activity(); });
  row->addWidget(load);
  layout->addLayout(row);
  for (QComboBox* box : {activity_agent_box_, activity_kind_box_, activity_range_box_}) {
    connect(box, QOverload<int>::of(&QComboBox::activated), this, [this](int) { refresh_activity(); });
  }

  activity_note_ = muted_label(page, QStringLiteral(
      "Tasks, work sessions and workspaces with the files they touched and the commands they "
      "ran (at most 100 items)."));
  activity_note_->setObjectName("caOverviewActivityNote");
  layout->addWidget(activity_note_);

  activity_tree_ = new QTreeWidget(page);
  activity_tree_->setObjectName("caOverviewActivityTree");
  activity_tree_->setColumnCount(7);
  activity_tree_->setHeaderLabels({QStringLiteral("Title"), QStringLiteral("Kind"),
                                   QStringLiteral("Status"), QStringLiteral("Agents"),
                                   QStringLiteral("Messages"), QStringLiteral("Captures"),
                                   QStringLiteral("Updated")});
  activity_tree_->setUniformRowHeights(true);
  // The title column (file paths and commands) takes the spare width; the others fit.
  activity_tree_->header()->setStretchLastSection(false);
  activity_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int col = 1; col < 7; ++col) {
    activity_tree_->header()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
  }
  layout->addWidget(activity_tree_, 1);
  return page;
}

}  // namespace rp::dashboard::ca_overview_ops
