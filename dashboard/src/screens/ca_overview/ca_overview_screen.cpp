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
    if (batch->failed) {
      // Keep the previous roster, tasks and KPIs. Only the error line changes.
      show_error(batch->error);
      return;
    }
    show_error(std::string());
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
  return {kOverviewScreenId, "Agent Overview", "Agents",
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
