// ca-overview: the React Work -> Dashboard view (overview, timeline, activity) over CA control.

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

namespace rp::dashboard::ca_overview_ops {

struct CaOverviewWidget::Batch {
  int remaining = 0;
  bool failed = false;
  std::string error;
  std::vector<AgentRow> agents;
  std::vector<MetricRow> metrics;
  std::vector<TaskRow> tasks;
  SendCounts sends;
  int64_t pending_wakes = -1;
};

CaOverviewWidget::CaOverviewWidget(QWidget* parent, CaTransport* transport) : QWidget(parent) {
  if (transport) {
    transport_ = transport;
  } else {
    own_transport_ = std::make_unique<ApiTransport>(this);
    transport_ = own_transport_.get();
  }
  now_ = [] { return static_cast<int64_t>(QDateTime::currentSecsSinceEpoch()); };
  build_ui();
}

CaOverviewWidget::~CaOverviewWidget() = default;

void CaOverviewWidget::set_api(rp::dashboard::ApiClient* api) {
  if (own_transport_) own_transport_->use(api);
}

// ---------------------------------------------------------------------------- layout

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
  wq_layout->setContentsMargins(12, 10, 12, 10);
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
  wq_val_row->setContentsMargins(0, 0, 0, 0);
  wq_val_row->setSpacing(8);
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
  orion_row->setSpacing(10);
  orion_chart_ = new rp::dashboard::ui::OrionConstellationWidget(visuals_card);
  orion_chart_->setObjectName("caOverviewOrionConstellation");
  ribbon_chart_ = new rp::dashboard::ui::HandoffRibbonWidget(visuals_card);
  ribbon_chart_->setObjectName("caOverviewHandoffRibbon");
  orion_row->addWidget(orion_chart_, 1);
  orion_row->addWidget(ribbon_chart_, 1);
  visuals_layout->addLayout(orion_row);

  auto* charts_row = new QHBoxLayout();
  charts_row->setSpacing(10);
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

// ---------------------------------------------------------------------------- fetching

void CaOverviewWidget::show_error(const std::string& text) {
  error_label_->setText(qs(text));
  error_label_->setVisible(!text.empty());
  set_label_tone(error_label_, Tone::kError);
}

void CaOverviewWidget::refresh() {
  switch (tabs_->currentIndex()) {
    case 1: {
      const QString id = timeline_task_box_->currentData().toString();
      refresh_overview();  // keeps the task list fresh
      if (!id.isEmpty()) show_timeline(id.toStdString());
      break;
    }
    case 2:
      refresh_activity();
      break;
    default:
      refresh_overview();
  }
}

void CaOverviewWidget::refresh_overview() {
  auto batch = std::make_shared<Batch>();
  batch->remaining = 5;
  batch_ = batch;
  status_strip_->set_loading(QStringLiteral("Loading the work dashboard..."));

  auto finish = [this, batch](const char* what, const CaReply& reply,
                              const std::function<bool(const std::string&)>& parse) {
    if (batch != batch_) return;  // a newer refresh replaced this one
    if (!reply.ok()) {
      if (!batch->failed) batch->error = describe_failure(reply, what);
      batch->failed = true;
    } else if (!parse(reply.body)) {
      if (!batch->failed) batch->error = std::string(what) + " sent a reply this screen cannot read";
      batch->failed = true;
    }
    if (--batch->remaining > 0) return;
    status_strip_->clear();
    show_error(batch->failed ? batch->error : std::string());
    agents_ = batch->agents;
    tasks_ = batch->tasks;
    last_sends_ = batch->sends;
    last_pending_wakes_ = batch->pending_wakes;
    show_overview(build_overview(batch->agents, batch->metrics, batch->tasks, batch->sends,
                                 batch->pending_wakes));
    fill_task_box();
    fill_agent_box();
    updated_label_->setText(QStringLiteral("Updated %1").arg(
        QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"))));
  };

  // Each GET captures only `batch` (shared) and the widget (the transport drops replies
  // once the widget is gone).
  transport_->send("GET", "/ca/agents", {}, [finish, batch](const CaReply& r) {
    finish("Agents (/ca/agents)", r, [&](const std::string& b) { return parse_agents(b, batch->agents); });
  });
  transport_->send("GET", "/ca/metrics", {}, [finish, batch](const CaReply& r) {
    finish("Metrics (/ca/metrics)", r, [&](const std::string& b) { return parse_metrics(b, batch->metrics); });
  });
  transport_->send("GET", "/ca/tasks", {}, [finish, batch](const CaReply& r) {
    finish("Tasks (/ca/tasks)", r, [&](const std::string& b) { return parse_tasks(b, batch->tasks); });
  });
  transport_->send("GET", "/ca/messages/counts", {}, [finish, batch](const CaReply& r) {
    finish("Send counts (/ca/messages/counts)", r,
           [&](const std::string& b) { return parse_send_counts(b, batch->sends); });
  });
  transport_->send("GET", "/ca/wakes?pending_only=true", {}, [finish, batch](const CaReply& r) {
    finish("Pending wakes (/ca/wakes)", r, [&](const std::string& b) {
      batch->pending_wakes = count_array(b);
      return batch->pending_wakes >= 0;
    });
  });
}

void CaOverviewWidget::show_overview(const OverviewModel& model) {
  for (size_t i = 0; i < kpi_values_.size(); ++i) {
    if (i < model.kpis.size()) {
      kpi_titles_[i]->setText(qs(model.kpis[i].title));
      kpi_values_[i]->setText(qs(model.kpis[i].value));
      kpi_captions_[i]->setText(qs(model.kpis[i].caption));
    }
  }

  collab_table_->setRowCount(static_cast<int>(model.collaboration.size()));
  int row = 0;
  for (const auto& [label, count] : model.collaboration) {
    collab_table_->setItem(row, 0, cell(label));
    auto* value = num_cell(group_digits(count));
    if (label == "Pending wakes" && count > 0) set_item_tone(value, this, Tone::kWarn);
    collab_table_->setItem(row, 1, value);
    ++row;
  }
  fit_columns(collab_table_);
  // Tall enough for every count without a scroll bar (5 or 6 rows).
  collab_table_->setMinimumHeight(std::max(170, collab_table_->horizontalHeader()->sizeHint().height() +
                                                    collab_table_->verticalHeader()->length() +
                                                    2 * collab_table_->frameWidth() + 2));

  QStringList parts;
  for (const auto& [status, count] : model.task_statuses) {
    parts << QStringLiteral("%1 %2").arg(qs(group_digits(count)), qs(status));
  }
  status_summary_->setText(parts.isEmpty() ? QStringLiteral("No workflow tasks yet.")
                                           : QStringLiteral("Tasks by status: ") + parts.join(", "));

  recent_table_->setRowCount(static_cast<int>(model.recent_tasks.size()));
  row = 0;
  for (const auto& task : model.recent_tasks) {
    auto* status = cell(task.status);
    set_item_tone(status, this, task_status_tone(task.status));
    recent_table_->setItem(row, 0, status);
    recent_table_->setItem(row, 1, cell(task.updated_at));
    auto* title = cell(task.title.empty() ? task.id : task.title);
    title->setData(Qt::UserRole, qs(task.id));
    recent_table_->setItem(row, 2, title);
    ++row;
  }
  fit_columns(recent_table_);

  roster_table_->setRowCount(static_cast<int>(model.roster.size()));
  row = 0;
  for (const auto& agent : model.roster) {
    roster_table_->setItem(row, 0, cell(agent.display_name));
    auto* id = cell(agent.agent_id);
    set_item_tone(id, this, Tone::kMuted);
    roster_table_->setItem(row, 1, id);
    roster_table_->setItem(row, 2, cell(agent.oversight_role.empty() ? "-" : agent.oversight_role));
    auto* team = cell(agent.team_member ? "Team" : "Roster only");
    set_item_tone(team, this, agent.team_member ? Tone::kOk : Tone::kMuted);
    roster_table_->setItem(row, 3, team);
    const MetricRow& m = agent.metrics;
    roster_table_->setItem(row, 4, num_cell(agent.has_metrics ? group_digits(m.provider_calls) : "-"));
    roster_table_->setItem(row, 5, num_cell(agent.has_metrics ? group_digits(m.lines_written) : "-"));
    roster_table_->setItem(row, 6, num_cell(agent.has_metrics ? group_digits(m.tokens_used) : "-"));
    roster_table_->setItem(row, 7, num_cell(agent.has_metrics ? group_digits(m.tokens_cached) : "-"));
    roster_table_->setItem(row, 8, cell(agent.has_metrics ? m.updated_at : ""));
    ++row;
  }
  fit_columns(roster_table_);
  update_hub_visuals(model);
}

namespace {

QString format_waiting_age_badge(int64_t age_minutes) {
  if (age_minutes < 0) return QStringLiteral("Oldest: unknown");
  if (age_minutes == 0) return QStringLiteral("Oldest: <1m");
  if (age_minutes < 60) return QStringLiteral("Oldest: %1m").arg(age_minutes);
  const int64_t hours = age_minutes / 60;
  const int64_t rem_m = age_minutes % 60;
  if (hours < 24) {
    if (rem_m == 0) return QStringLiteral("Oldest: %1h").arg(hours);
    return QStringLiteral("Oldest: %1h %2m").arg(hours).arg(rem_m);
  }
  const int64_t days = hours / 24;
  const int64_t rem_h = hours % 24;
  if (rem_h == 0) return QStringLiteral("Oldest: %1d").arg(days);
  return QStringLiteral("Oldest: %1d %2h").arg(days).arg(rem_h);
}

}  // namespace

void CaOverviewWidget::set_reduced_motion(bool reduced) {
  reduced_motion_ = reduced;
  if (orion_chart_) orion_chart_->set_reduced_motion(reduced);
  if (ribbon_chart_) ribbon_chart_->set_reduced_motion(reduced);
  if (activity_scrubber_) activity_scrubber_->set_reduced_motion(reduced);
}

void CaOverviewWidget::set_waiting_questions_count(int count, int64_t oldest_age_minutes) {
  waiting_questions_count_ = std::max(0, count);
  oldest_waiting_age_minutes_ = (waiting_questions_count_ > 0) ? oldest_age_minutes : -1;
  if (!waiting_questions_btn_ || !waiting_questions_value_ || !waiting_questions_caption_) return;
  waiting_questions_value_->setText(QString::number(waiting_questions_count_));
  const bool has_waiting = waiting_questions_count_ > 0;
  const bool is_urgent = has_waiting && oldest_waiting_age_minutes_ > 60;
  waiting_questions_caption_->setText(
      is_urgent
          ? QStringLiteral("Waiting over 1h · click to answer")
          : (has_waiting ? QStringLiteral("Needs Cross's reply · click to open")
                         : QStringLiteral("All caught up · click to view")));
  waiting_questions_btn_->setProperty(
      "pillTone",
      is_urgent ? QStringLiteral("error")
                : (has_waiting ? QStringLiteral("warn") : QStringLiteral("muted")));
  waiting_questions_btn_->setProperty("attention", has_waiting);
  waiting_questions_btn_->setProperty("urgent", is_urgent);
  set_label_tone(waiting_questions_value_,
                 is_urgent ? Tone::kError : (has_waiting ? Tone::kWarn : Tone::kNormal));

  const auto& pal = active_palette(this);
  const QColor highlight = is_urgent ? QColor(pal.error) : QColor(pal.warn);
  const QColor border = has_waiting ? highlight : QColor(pal.border);
  const QColor bg = has_waiting ? highlight : QColor(pal.bg_raised);
  QColor tinted = bg;
  if (has_waiting) tinted.setAlpha(is_urgent ? 46 : 36);

  if (waiting_questions_age_label_) {
    if (has_waiting) {
      waiting_questions_age_label_->setText(format_waiting_age_badge(oldest_waiting_age_minutes_));
      waiting_questions_age_label_->setProperty("urgent", is_urgent);
      const bool known = oldest_waiting_age_minutes_ >= 0;
      const QColor fg = is_urgent ? QColor(pal.error)
                                  : (known ? QColor(pal.warn) : QColor(pal.text_muted));
      QColor pill_bg = fg;
      pill_bg.setAlpha(is_urgent ? 44 : 28);
      waiting_questions_age_label_->setStyleSheet(
          QStringLiteral("QLabel#caOverviewWaitingCrossAge { color: %1; background: rgba(%2, %3, "
                         "%4, %5); border: 1px solid %1; border-radius: 9px; padding: 2px 7px; }")
              .arg(fg.name())
              .arg(pill_bg.red())
              .arg(pill_bg.green())
              .arg(pill_bg.blue())
              .arg(pill_bg.alpha()));
      waiting_questions_age_label_->show();
    } else {
      waiting_questions_age_label_->clear();
      waiting_questions_age_label_->setProperty("urgent", false);
      waiting_questions_age_label_->hide();
    }
  }

  waiting_questions_btn_->setStyleSheet(
      QStringLiteral("QPushButton#caOverviewWaitingCrossCard { text-align: left; border: %1px solid %2; "
                     "border-radius: 8px; background: rgba(%3, %4, %5, %6); }")
          .arg(has_waiting ? 2 : 1)
          .arg(border.name())
          .arg(tinted.red())
          .arg(tinted.green())
          .arg(tinted.blue())
          .arg(tinted.alpha()));
  if (waiting_questions_btn_->style()) {
    waiting_questions_btn_->style()->unpolish(waiting_questions_btn_);
    waiting_questions_btn_->style()->polish(waiting_questions_btn_);
  }
}

namespace {

int parse_iso_utc_hour(const std::string& iso) {
  if (iso.empty()) return -1;
  const QDateTime dt = QDateTime::fromString(QString::fromStdString(iso), Qt::ISODate);
  if (!dt.isValid()) return -1;
  return dt.toUTC().time().hour();
}

int64_t parse_iso_utc_secs(const std::string& iso) {
  if (iso.empty()) return -1;
  const QDateTime dt = QDateTime::fromString(QString::fromStdString(iso), Qt::ISODate);
  if (!dt.isValid()) return -1;
  return static_cast<int64_t>(dt.toUTC().toSecsSinceEpoch());
}

}  // namespace

void CaOverviewWidget::update_hub_visuals(const OverviewModel& model) {
  if (throughput_chart_) {
    std::vector<rp::dashboard::ui::AgentThroughput> bars;
    bars.reserve(model.roster.size());
    for (const auto& agent : model.roster) {
      rp::dashboard::ui::AgentThroughput row;
      row.agent_id = qs(agent.agent_id);
      row.display_name = qs(agent.display_name);
      if (agent.has_metrics) {
        row.provider_calls = agent.metrics.provider_calls;
        row.lines_written = agent.metrics.lines_written;
      }
      bars.push_back(std::move(row));
    }
    throughput_chart_->set_data(bars);
  }

  if (heatmap_chart_) {
    std::vector<rp::dashboard::ui::HeatmapRow> rows;
    rows.reserve(model.roster.size());
    for (const auto& agent : model.roster) {
      rp::dashboard::ui::HeatmapRow hrow;
      hrow.agent_id = qs(agent.agent_id);
      hrow.display_name = qs(agent.display_name);
      hrow.provenance = agent.has_metrics ? rp::dashboard::ui::Provenance::Estimated
                                          : rp::dashboard::ui::Provenance::Unknown;
      if (agent.has_metrics) {
        const int hour = parse_iso_utc_hour(agent.metrics.updated_at);
        if (hour >= 0 && hour < 24) {
          const int weight = static_cast<int>(std::clamp<int64_t>(agent.metrics.provider_calls, 1, 999));
          hrow.hourly_counts[static_cast<size_t>(hour)] += weight;
        }
      }
      rows.push_back(std::move(hrow));
    }
    heatmap_chart_->set_rows(rows);
  }

  if (orion_chart_ || ribbon_chart_) {
    int failed_tasks = 0;
    int paused_tasks = 0;
    for (const auto& t : tasks_) {
      const QString st = qs(t.status).toLower();
      if (st.contains(QStringLiteral("fail")) || st.contains(QStringLiteral("error"))) {
        ++failed_tasks;
      } else if (st.contains(QStringLiteral("pause")) || st.contains(QStringLiteral("block")) ||
                 st.contains(QStringLiteral("wait"))) {
        ++paused_tasks;
      }
    }
    const bool has_stuck_work = (failed_tasks > 0 || paused_tasks > 0 || last_pending_wakes_ > 0);
    QStringList stuck_parts;
    if (failed_tasks > 0) stuck_parts << QStringLiteral("%1 failed").arg(failed_tasks);
    if (paused_tasks > 0) stuck_parts << QStringLiteral("%1 paused").arg(paused_tasks);
    if (last_pending_wakes_ > 0) {
      stuck_parts << QStringLiteral("%1 pending wakes").arg(last_pending_wakes_);
    }
    const QString stuck_summary = stuck_parts.join(QStringLiteral(" · "));

    std::vector<rp::dashboard::ui::OrionNode> nodes;
    nodes.reserve(model.roster.size());
    std::unordered_map<std::string, QString> display_of;
    int lead_idx = -1;
    for (size_t i = 0; i < model.roster.size(); ++i) {
      const auto& agent = model.roster[i];
      display_of[agent.agent_id] = qs(agent.display_name.empty() ? agent.agent_id : agent.display_name);
      rp::dashboard::ui::OrionNode node;
      node.agent_id = qs(agent.agent_id);
      node.display_name = display_of[agent.agent_id];
      node.role = qs(agent.oversight_role);
      node.team_member = agent.team_member;
      if (agent.has_metrics) {
        node.activity_weight = std::max<int64_t>(1, agent.metrics.provider_calls);
        node.provenance = rp::dashboard::ui::Provenance::Measured;
      } else {
        node.activity_weight = 0;
        node.provenance = rp::dashboard::ui::Provenance::Unknown;
      }
      const QString role_l = node.role.toLower();
      if (lead_idx < 0 &&
          (role_l.contains(QStringLiteral("lead")) || role_l.contains(QStringLiteral("captain")) ||
           role_l.contains(QStringLiteral("mate")) || agent.team_member)) {
        lead_idx = static_cast<int>(i);
      }
      nodes.push_back(std::move(node));
    }
    if (lead_idx < 0 && !nodes.empty()) lead_idx = 0;

    std::vector<rp::dashboard::ui::OrionEdge> edges;
    std::vector<rp::dashboard::ui::HandoffFlow> flows;

    // 1. Prefer measured edges from loaded timeline events if available.
    std::map<std::pair<QString, QString>, rp::dashboard::ui::OrionEdge> measured_map;
    for (const auto& ev : timeline_events_) {
      if (ev.actor.empty() || ev.target.empty() || ev.actor == ev.target) continue;
      const QString from = qs(ev.actor);
      const QString to = qs(ev.target);
      auto& e = measured_map[{from, to}];
      if (e.from_agent.isEmpty()) {
        e.from_agent = from;
        e.to_agent = to;
        e.count = 0;
        e.kind = qs(ev.event_type.empty() ? "handoff" : ev.event_type);
        e.provenance = rp::dashboard::ui::Provenance::Measured;
      }
      ++e.count;
      const QString st = qs(ev.status).toLower();
      if (st.contains(QStringLiteral("fail")) || st.contains(QStringLiteral("pause")) ||
          st.contains(QStringLiteral("block"))) {
        e.stuck = true;
      }
      if (e.detail.isEmpty() && !ev.summary.empty()) e.detail = qs(ev.summary);
    }
    for (const auto& [pair, edge] : measured_map) {
      edges.push_back(edge);
      rp::dashboard::ui::HandoffFlow fl;
      fl.from_agent = edge.from_agent;
      fl.from_label = display_of.count(edge.from_agent.toStdString())
                          ? display_of[edge.from_agent.toStdString()]
                          : edge.from_agent;
      fl.to_agent = edge.to_agent;
      fl.to_label = display_of.count(edge.to_agent.toStdString())
                        ? display_of[edge.to_agent.toStdString()]
                        : edge.to_agent;
      fl.count = edge.count;
      fl.kind = edge.kind;
      fl.stuck = edge.stuck;
      fl.detail = edge.detail;
      fl.provenance = rp::dashboard::ui::Provenance::Measured;
      flows.push_back(std::move(fl));
    }

    // 2. When no measured timeline edges are loaded yet, derive honest ESTIMATED
    //    collaboration/handoff edges from already-fetched overview counts (zero new polling).
    const int64_t total_handoffs = last_sends_.tasks + last_sends_.wakes + last_sends_.goals;
    if (edges.empty() && nodes.size() >= 2 && (total_handoffs > 0 || has_stuck_work)) {
      const auto& hub = nodes[static_cast<size_t>(lead_idx)];
      for (size_t i = 0; i < nodes.size(); ++i) {
        if (static_cast<int>(i) == lead_idx) continue;
        const auto& peer = nodes[i];
        const bool is_wake_edge = (last_pending_wakes_ > 0 && (i == 1 || (lead_idx == 1 && i == 0)));
        const int64_t weight =
            std::max<int64_t>(1, is_wake_edge ? std::max<int64_t>(1, last_pending_wakes_)
                                              : std::max<int64_t>(1, total_handoffs /
                                                                         static_cast<int64_t>(
                                                                             nodes.size() - 1)));
        rp::dashboard::ui::OrionEdge e;
        e.from_agent = hub.agent_id;
        e.to_agent = peer.agent_id;
        e.count = weight;
        e.kind = is_wake_edge ? QStringLiteral("wake") : QStringLiteral("handoff");
        e.stuck = is_wake_edge && has_stuck_work;
        e.detail = e.stuck ? stuck_summary
                           : QStringLiteral("Derived from overview send counts (%1 tasks, %2 wakes)")
                                 .arg(last_sends_.tasks)
                                 .arg(last_sends_.wakes);
        e.provenance = rp::dashboard::ui::Provenance::Estimated;
        edges.push_back(e);

        rp::dashboard::ui::HandoffFlow fl;
        fl.from_agent = hub.agent_id;
        fl.from_label = hub.display_name;
        fl.to_agent = peer.agent_id;
        fl.to_label = peer.display_name;
        fl.count = weight;
        fl.kind = e.kind;
        fl.stuck = e.stuck;
        fl.detail = e.detail;
        fl.provenance = rp::dashboard::ui::Provenance::Estimated;
        flows.push_back(std::move(fl));

        if (e.stuck) {
          nodes[i].stuck = true;
          nodes[i].stuck_reason = stuck_summary;
        }
      }
    }

    if (has_stuck_work && lead_idx >= 0 && lead_idx < static_cast<int>(nodes.size())) {
      bool any_marked = false;
      for (const auto& n : nodes) {
        if (n.stuck) {
          any_marked = true;
          break;
        }
      }
      if (!any_marked) {
        nodes[static_cast<size_t>(lead_idx)].stuck = true;
        nodes[static_cast<size_t>(lead_idx)].stuck_reason = stuck_summary;
      }
    }

    if (orion_chart_) orion_chart_->set_graph(nodes, edges);
    if (ribbon_chart_) ribbon_chart_->set_flows(flows);
  }

  rebuild_scrubber_events();
}

void CaOverviewWidget::rebuild_scrubber_events() {
  if (!activity_scrubber_) return;
  const std::string win = activity_scrubber_->current_window().toStdString();
  const auto span = range_seconds(win);
  const int64_t now_secs = now_ ? now_() : static_cast<int64_t>(QDateTime::currentSecsSinceEpoch());

  struct TimedTask {
    const TaskRow* task = nullptr;
    int64_t ts = -1;
  };
  std::vector<TimedTask> filtered;
  filtered.reserve(tasks_.size());
  for (const auto& task : tasks_) {
    const int64_t ts = parse_iso_utc_secs(task.updated_at.empty() ? task.created_at : task.updated_at);
    if (span.has_value() && ts >= 0 && now_secs > 0 && ts < now_secs - *span) {
      continue;
    }
    filtered.push_back({&task, ts});
  }
  std::sort(filtered.begin(), filtered.end(), [](const TimedTask& a, const TimedTask& b) {
    if (a.ts != b.ts) return a.ts < b.ts;
    return a.task->id < b.task->id;
  });

  int64_t min_ts = -1;
  int64_t max_ts = -1;
  for (const auto& item : filtered) {
    if (item.ts < 0) continue;
    if (min_ts < 0 || item.ts < min_ts) min_ts = item.ts;
    if (max_ts < 0 || item.ts > max_ts) max_ts = item.ts;
  }

  std::vector<rp::dashboard::ui::ScrubberEvent> events;
  events.reserve(filtered.size());
  for (size_t i = 0; i < filtered.size(); ++i) {
    const TaskRow& t = *filtered[i].task;
    rp::dashboard::ui::ScrubberEvent ev;
    ev.id = qs(t.id);
    ev.label = qs(t.title.empty() ? t.id : t.title);
    ev.actor = QStringLiteral("task");
    ev.status = qs(t.status);
    ev.timestamp_text = qs(t.updated_at.empty() ? t.created_at : t.updated_at);
    ev.provenance = rp::dashboard::ui::Provenance::Measured;
    if (filtered[i].ts >= 0 && min_ts >= 0 && max_ts > min_ts) {
      ev.normalized_pos =
          static_cast<double>(filtered[i].ts - min_ts) / static_cast<double>(max_ts - min_ts);
    } else if (filtered.size() > 1) {
      ev.normalized_pos = static_cast<double>(i) / static_cast<double>(filtered.size() - 1);
    } else {
      ev.normalized_pos = 0.5;
    }
    events.push_back(std::move(ev));
  }
  activity_scrubber_->set_events(events);
}

void CaOverviewWidget::select_agent_in_roster(const QString& agent_id) {
  if (orion_chart_) orion_chart_->set_selected_agent(agent_id);
  if (ribbon_chart_) ribbon_chart_->set_selected_agent(agent_id);
  if (throughput_chart_) throughput_chart_->set_selected_agent(agent_id);
  if (heatmap_chart_) heatmap_chart_->set_selected_agent(agent_id);
  if (roster_table_) {
    for (int r = 0; r < roster_table_->rowCount(); ++r) {
      auto* item = roster_table_->item(r, 1);
      if (item && item->text() == agent_id) {
        roster_table_->selectRow(r);
        roster_table_->scrollToItem(item);
        break;
      }
    }
  }
  emit agent_selected(agent_id);
}

void CaOverviewWidget::filter_activity_by_agent(const QString& agent_id) {
  if (activity_agent_box_) {
    const int idx = activity_agent_box_->findData(agent_id);
    if (idx >= 0) activity_agent_box_->setCurrentIndex(idx);
  }
  select_tab("activity");
  refresh_activity();
}

void CaOverviewWidget::fill_task_box() {
  const QString current = timeline_task_box_->currentData().toString();
  timeline_task_box_->clear();
  for (const auto& task : tasks_) {
    timeline_task_box_->addItem(
        QStringLiteral("%1  [%2]").arg(qs(task.title.empty() ? task.id : task.title), qs(task.status)),
        qs(task.id));
  }
  const int keep = timeline_task_box_->findData(
      pending_timeline_task_.empty() ? current : qs(pending_timeline_task_));
  if (keep >= 0) timeline_task_box_->setCurrentIndex(keep);
  if (tasks_.empty()) timeline_header_->setText(QStringLiteral("No workflow tasks yet."));
}

void CaOverviewWidget::fill_agent_box() {
  const QString current = activity_agent_box_->currentData().toString();
  activity_agent_box_->clear();
  activity_agent_box_->addItem(QStringLiteral("All agents"), QString());
  for (const auto& agent : agents_) {
    activity_agent_box_->addItem(qs(agent.display_name + " (" + agent.id + ")"), qs(agent.id));
  }
  const int keep = activity_agent_box_->findData(current);
  activity_agent_box_->setCurrentIndex(keep >= 0 ? keep : 0);
}

void CaOverviewWidget::show_timeline(const std::string& task_id) {
  if (task_id.empty()) return;
  pending_timeline_task_ = task_id;
  const int index = timeline_task_box_->findData(qs(task_id));
  if (index >= 0) timeline_task_box_->setCurrentIndex(index);
  const int generation = ++timeline_generation_;
  timeline_header_->setText(QStringLiteral("Loading the timeline..."));
  transport_->send("GET", timeline_path(task_id), {}, [this, generation](const CaReply& reply) {
    if (generation != timeline_generation_) return;
    if (!reply.ok()) {
      timeline_events_.clear();
      timeline_table_->setRowCount(0);
      timeline_detail_->clear();
      timeline_header_->setText(qs(describe_failure(reply, "The task timeline")));
      set_label_tone(timeline_header_, Tone::kError);
      return;
    }
    TaskTimeline timeline;
    if (!parse_timeline(reply.body, timeline)) {
      timeline_header_->setText(QStringLiteral("The task timeline sent a reply this screen cannot read."));
      set_label_tone(timeline_header_, Tone::kError);
      return;
    }
    show_timeline_model(timeline);
  });
}

void CaOverviewWidget::show_timeline_model(const TaskTimeline& timeline) {
  QString header = QStringLiteral("%1 | status %2 | %3 events | duration %4")
                       .arg(qs(timeline.title.empty() ? timeline.task_id : timeline.title),
                            qs(timeline.status), QString::number(timeline.events.size()),
                            qs(format_duration(timeline.duration_seconds)));
  if (!timeline.involved_agents.empty()) {
    QStringList agents;
    for (const auto& a : timeline.involved_agents) agents << qs(a);
    header += QStringLiteral(" | agents ") + agents.join(", ");
  }
  if (timeline.is_paused) header += QStringLiteral(" | paused");
  if (!timeline.failure_reason.empty()) header += QStringLiteral("\n") + qs(timeline.failure_reason);
  timeline_header_->setText(header);
  set_label_tone(timeline_header_, task_status_tone(timeline.status));

  timeline_events_ = timeline.events;
  timeline_detail_->clear();
  timeline_table_->setRowCount(static_cast<int>(timeline_events_.size()));
  int row = 0;
  for (const auto& ev : timeline_events_) {
    timeline_table_->setItem(row, 0, cell(ev.timestamp));
    timeline_table_->setItem(row, 1, cell(ev.event_type));
    timeline_table_->setItem(row, 2, num_cell(ev.step_index ? std::to_string(*ev.step_index + 1) : ""));
    timeline_table_->setItem(row, 3, cell(ev.actor));
    timeline_table_->setItem(row, 4, cell(ev.target));
    auto* status = cell(ev.status);
    set_item_tone(status, this, timeline_status_tone(ev.status));
    timeline_table_->setItem(row, 5, status);
    timeline_table_->setItem(row, 6, cell(ev.summary));
    ++row;
  }
  fit_columns(timeline_table_, 260);
  if (!timeline_events_.empty()) {
    // selectRow does not signal currentCellChanged when row 0 was already current (a reload
    // of the same task), so the detail is set here too.
    timeline_table_->selectRow(0);
    timeline_detail_->setPlainText(qs(timeline_events_.front().detail));
  }
}

void CaOverviewWidget::refresh_activity() {
  activity_loaded_ = true;
  const std::string path = activity_path(
      activity_agent_box_->currentData().toString().toStdString(),
      activity_kind_box_->currentData().toString().toStdString(),
      activity_range_box_->currentData().toString().toStdString(), now_ ? now_() : 0);
  const int generation = ++activity_generation_;
  activity_note_->setText(QStringLiteral("Loading activity..."));
  set_label_tone(activity_note_, Tone::kNormal);
  transport_->send("GET", path, {}, [this, generation](const CaReply& reply) {
    if (generation != activity_generation_) return;
    if (!reply.ok()) {
      activity_tree_->clear();
      activity_note_->setText(qs(describe_failure(reply, "Activity (/ca/activity)")));
      set_label_tone(activity_note_, Tone::kError);
      return;
    }
    std::vector<ActivityItem> items;
    if (!parse_activity(reply.body, items)) {
      activity_note_->setText(QStringLiteral("Activity sent a reply this screen cannot read."));
      set_label_tone(activity_note_, Tone::kError);
      return;
    }
    show_activity(items);
  });
}

void CaOverviewWidget::show_activity(const std::vector<ActivityItem>& items) {
  activity_tree_->clear();
  size_t files = 0, commands = 0;
  for (const auto& item : items) {
    auto* top = new QTreeWidgetItem(activity_tree_);
    top->setText(0, qs(item.title.empty() ? item.id : item.title));
    top->setToolTip(0, qs(item.workspace_path.empty() ? item.id : item.id + "\n" + item.workspace_path));
    top->setText(1, qs(item.kind));
    top->setText(2, qs(item.status));
    const QColor tone = tone_color(this, task_status_tone(item.status));
    if (tone.isValid()) top->setForeground(2, tone);
    QStringList agents;
    for (const auto& a : item.agents) agents << qs(a);
    top->setText(3, agents.join(", "));
    top->setText(4, QString::number(item.message_count));
    top->setText(5, QString::number(item.capture_count));
    top->setText(6, qs(item.updated_at));
    for (const auto& f : item.files) {
      auto* child = new QTreeWidgetItem(top);
      child->setText(0, QStringLiteral("file  ") + qs(f.path));
      child->setToolTip(0, qs(f.path));
      child->setText(1, qs(f.operation));
      child->setText(2, qs(f.status));
      child->setText(6, qs(f.observed_at));
      ++files;
    }
    for (const auto& c : item.commands) {
      auto* child = new QTreeWidgetItem(top);
      child->setText(0, QStringLiteral("command  ") + qs(c.raw));
      child->setToolTip(0, qs(c.raw));
      child->setText(1, qs(c.source));
      child->setText(3, qs(c.attribution));
      child->setText(6, qs(c.observed_at));
      ++commands;
    }
  }
  activity_tree_->expandToDepth(0);
  activity_note_->setText(
      items.empty() ? QStringLiteral("No activity matches these filters.")
                    : QStringLiteral("%1 items, %2 file touches, %3 commands.")
                          .arg(items.size())
                          .arg(files)
                          .arg(commands));
  set_label_tone(activity_note_, items.empty() ? Tone::kMuted : Tone::kNormal);

  // Enrich the 24h x Agents heatmap from observed activity timestamps when available.
  if (heatmap_chart_ && !items.empty()) {
    std::unordered_map<std::string, rp::dashboard::ui::HeatmapRow> by_agent;
    for (const auto& existing : heatmap_chart_->rows()) {
      by_agent[existing.agent_id.toStdString()] = existing;
    }
    bool any_observed = false;
    for (const auto& item : items) {
      const int item_hour = parse_iso_utc_hour(item.updated_at.empty() ? item.started_at : item.updated_at);
      for (const auto& agent_id : item.agents) {
        auto& row = by_agent[agent_id];
        if (row.agent_id.isEmpty()) {
          row.agent_id = qs(agent_id);
          row.display_name = qs(agent_id);
        }
        if (item_hour >= 0 && item_hour < 24) {
          row.hourly_counts[static_cast<size_t>(item_hour)] += 1;
          row.provenance = rp::dashboard::ui::Provenance::Measured;
          any_observed = true;
        }
      }
      for (const auto& cmd : item.commands) {
        if (cmd.attribution.empty()) continue;
        const int h = parse_iso_utc_hour(cmd.observed_at);
        if (h >= 0 && h < 24) {
          auto& row = by_agent[cmd.attribution];
          if (row.agent_id.isEmpty()) {
            row.agent_id = qs(cmd.attribution);
            row.display_name = qs(cmd.attribution);
          }
          row.hourly_counts[static_cast<size_t>(h)] += 1;
          row.provenance = rp::dashboard::ui::Provenance::Measured;
          any_observed = true;
        }
      }
    }
    if (any_observed) {
      std::vector<rp::dashboard::ui::HeatmapRow> updated;
      updated.reserve(by_agent.size());
      for (auto& entry : by_agent) {
        updated.push_back(std::move(entry.second));
      }
      std::sort(updated.begin(), updated.end(), [](const auto& a, const auto& b) {
        return a.agent_id < b.agent_id;
      });
      heatmap_chart_->set_rows(updated);
    }
  }
}

void CaOverviewWidget::select_tab(const std::string& id) {
  if (id == "overview") tabs_->setCurrentIndex(0);
  else if (id == "timeline") tabs_->setCurrentIndex(1);
  else if (id == "activity") tabs_->setCurrentIndex(2);
}

// ---------------------------------------------------------------------------- screen

CaOverviewScreen::CaOverviewScreen(QWidget* parent, CaTransport* transport) {
  widget_ = new CaOverviewWidget(parent, transport);
}

rp::dashboard::ScreenDescriptor CaOverviewScreen::descriptor() const {
  return {kOverviewScreenId, "Overview", "Agents",
          "Work dashboard: usage KPIs, collaboration counts, task timeline and activity"};
}

void CaOverviewScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void CaOverviewScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto tab = request.params.find("tab");
  if (tab != request.params.end()) widget_->select_tab(tab->second);
  widget_->refresh_overview();
  const auto task = request.params.find("task_id");
  if (task != request.params.end() && !task->second.empty()) {
    widget_->select_tab("timeline");
    widget_->show_timeline(task->second);
  } else if (widget_->tabs()->currentIndex() == 2) {
    widget_->refresh_activity();
  }
}

std::vector<rp::dashboard::ScreenCommand> CaOverviewScreen::commands() {
  return {
      {"ca-overview.refresh", "Refresh the work dashboard", "Agents", "", "overview dashboard ca refresh",
       [w = widget_]() { w->refresh(); }},
      {"ca-overview.timeline", "Show the task timeline", "Agents", "", "timeline task ca",
       [w = widget_]() { w->select_tab("timeline"); }},
      {"ca-overview.activity", "Show agent activity", "Agents", "", "activity files commands ca",
       [w = widget_]() {
         w->select_tab("activity");
         w->refresh_activity();
       }},
  };
}

}  // namespace rp::dashboard::ca_overview_ops
