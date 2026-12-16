// ca-overview: hub visuals, the event scrubber, the task timeline view and the activity view.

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

}  // namespace rp::dashboard::ca_overview_ops
