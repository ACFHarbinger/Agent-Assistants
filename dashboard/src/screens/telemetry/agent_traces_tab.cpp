// Native Qt 6 "Agent Traces" tab inside Command Telemetry (AGENT-TELEMETRY-V1).

#include "agent_traces_tab.hpp"

#include <QAbstractItemView>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <fstream>
#include <set>

#include "ui/theme/theme_colors.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::telemetry {

namespace {

QLabel* section_title(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

QTableWidget* make_trace_table(QWidget* parent, const QStringList& headers) {
  auto* table = new QTableWidget(parent);
  table->setColumnCount(headers.size());
  table->setHorizontalHeaderLabels(headers);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setAlternatingRowColors(true);
  table->horizontalHeader()->setStretchLastSection(true);
  table->verticalHeader()->setVisible(false);
  table->setShowGrid(false);
  return table;
}

void set_table_row(QTableWidget* table, int row, const QStringList& cells, const char* tone = "",
                   const char* tint = "") {
  for (int col = 0; col < cells.size(); ++col) {
    auto* item = new QTableWidgetItem(cells[col]);
    if (tone && *tone) ui::set_item_tone(table, item, tone);
    if (tint && *tint) ui::set_item_tint(table, item, tint);
    table->setItem(row, col, item);
  }
}

QString join_strings(const std::vector<std::string>& items) {
  QString out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) out += QStringLiteral(", ");
    out += QString::fromStdString(items[i]);
  }
  return out;
}

}  // namespace

AgentTracesTab::AgentTracesTab(QWidget* parent) : QWidget(parent) {
  load_pinned_agents();
  build_ui();
  render();
}

void AgentTracesTab::build_ui() {
  auto* root = new QVBoxLayout(this);
  auto* filters = new QHBoxLayout();
  agent_combo_ = new QComboBox(this);
  agent_combo_->addItem(QStringLiteral("All agents"), QString());
  for (const char* name : {"claude", "codex", "gemini", "grok", "vibe", "kimi"})
    agent_combo_->addItem(QString::fromLatin1(name), QString::fromLatin1(name));
  filters->addWidget(agent_combo_);
  severity_combo_ = new QComboBox(this);
  severity_combo_->addItem(QStringLiteral("All severities"), QString());
  for (const char* sev : {"HIGH", "MEDIUM", "LOW", "CLEAN"})
    severity_combo_->addItem(QString::fromLatin1(sev), QString::fromLatin1(sev));
  filters->addWidget(severity_combo_);
  worktree_edit_ = new QLineEdit(this);
  worktree_edit_->setPlaceholderText(QStringLiteral("worktree…"));
  filters->addWidget(worktree_edit_, 1);
  branch_edit_ = new QLineEdit(this);
  branch_edit_->setPlaceholderText(QStringLiteral("branch…"));
  filters->addWidget(branch_edit_, 1);
  since_edit_ = new QLineEdit(this);
  since_edit_->setPlaceholderText(QStringLiteral("since ISO (e.g. 2026-12-27T00:00:00Z)"));
  filters->addWidget(since_edit_, 1);
  apply_btn_ = new QPushButton(QStringLiteral("Apply"), this);
  connect(apply_btn_, &QPushButton::clicked, this, [this] { api_ ? reload() : render(); });
  filters->addWidget(apply_btn_);
  export_csv_btn_ = new QPushButton(QStringLiteral("Export CSV"), this);
  connect(export_csv_btn_, &QPushButton::clicked, this, [this] { export_csv_dialog(); });
  filters->addWidget(export_csv_btn_);
  root->addLayout(filters);

  auto re_filter = [this] { api_ ? reload() : render_sessions(); };
  connect(agent_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, re_filter);
  connect(severity_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, re_filter);
  connect(worktree_edit_, &QLineEdit::returnPressed, this, re_filter);
  connect(branch_edit_, &QLineEdit::returnPressed, this, re_filter);
  connect(since_edit_, &QLineEdit::returnPressed, this, re_filter);

  status_banner_ = new QLabel(this);
  status_banner_->setWordWrap(true);
  ui::set_boxed_tone(status_banner_, "info");
  root->addWidget(status_banner_);

  agent_tiles_strip_ = new QWidget(this);
  agent_tiles_layout_ = new QHBoxLayout(agent_tiles_strip_);
  agent_tiles_layout_->setContentsMargins(0, 0, 0, 0);
  agent_tiles_strip_->setVisible(false);
  root->addWidget(agent_tiles_strip_);

  classroom_view_ = new ClassroomView(this);
  classroom_view_->setVisible(false);
  connect(classroom_view_, &ClassroomView::desk_activated, this, [this](const QString& agent, const QString& session_id) {
    focus_agent_session(agent.toStdString(), session_id.toStdString());
  });
  root->addWidget(classroom_view_, 1);

  main_split_ = new QSplitter(Qt::Vertical, this);
  auto* main_split = main_split_;
  auto* top_split = new QSplitter(Qt::Horizontal, main_split);
  auto* sessions_box = new QWidget(top_split);
  auto* sessions_lay = new QVBoxLayout(sessions_box);
  sessions_lay->addWidget(section_title(sessions_box, QStringLiteral("Live & Recent Sessions")));
  sessions_table_ = make_trace_table(
      sessions_box, {QStringLiteral("Severity"), QStringLiteral("Agent"),
                     QStringLiteral("Status Pill"), QStringLiteral("Branch / Worktree"),
                     QStringLiteral("Started"), QStringLiteral("Tokens"),
                     QStringLiteral("Events"), QStringLiteral("Flags")});
  connect(sessions_table_, &QTableWidget::itemSelectionChanged, this, [this] {
    const auto* item = sessions_table_->item(sessions_table_->currentRow(), 0);
    if (!item) return;
    const std::string sid = item->data(Qt::UserRole).toString().toStdString();
    if (!sid.empty()) load_session_events(sid);
  });
  sessions_lay->addWidget(sessions_table_, 1);

  auto* timeline_box = new QWidget(top_split);
  auto* timeline_lay = new QVBoxLayout(timeline_box);
  timeline_lay->addWidget(section_title(timeline_box, QStringLiteral("Ordered Step Flow Timeline")));
  timeline_table_ = make_trace_table(
      timeline_box, {QStringLiteral("#"), QStringLiteral("Time"), QStringLiteral("Kind"),
                     QStringLiteral("Tool / Target / Command"), QStringLiteral("Exit"),
                     QStringLiteral("+/-"), QStringLiteral("Flags"), QStringLiteral("Summary")});
  connect(timeline_table_, &QTableWidget::itemSelectionChanged, this,
          [this] { update_step_detail(); });
  timeline_lay->addWidget(timeline_table_, 3);
  step_detail_ = new QPlainTextEdit(timeline_box);
  step_detail_->setReadOnly(true);
  step_detail_->setPlaceholderText(
      QStringLiteral("Select a timeline step to inspect command, diff stats, and flag evidence."));
  timeline_lay->addWidget(step_detail_, 1);
  timeline_lay->addWidget(section_title(timeline_box, QStringLiteral("Inline Visual Artifacts")));
  artifacts_empty_ = new QLabel(
      QStringLiteral("No visual artifacts referenced in this step or session yet."), timeline_box);
  ui::set_caption(artifacts_empty_, "muted");
  timeline_lay->addWidget(artifacts_empty_);
  artifacts_scroll_ = new QScrollArea(timeline_box);
  artifacts_scroll_->setWidgetResizable(true);
  artifacts_scroll_->setFrameShape(QFrame::NoFrame);
  artifacts_strip_ = new QWidget(artifacts_scroll_);
  artifacts_layout_ = new QHBoxLayout(artifacts_strip_);
  artifacts_layout_->setContentsMargins(0, 0, 0, 0);
  artifacts_scroll_->setWidget(artifacts_strip_);
  artifacts_scroll_->setVisible(false);
  timeline_lay->addWidget(artifacts_scroll_, 1);

  auto* bottom_split = new QSplitter(Qt::Horizontal, main_split);
  auto* hotspots_box = new QWidget(bottom_split);
  auto* hotspots_lay = new QVBoxLayout(hotspots_box);
  hotspots_lay->addWidget(section_title(hotspots_box, QStringLiteral("File Hotspots & Diff Audit")));
  hotspots_table_ = make_trace_table(
      hotspots_box, {QStringLiteral("File"), QStringLiteral("Touches"), QStringLiteral("Sessions"),
                     QStringLiteral("+/- Lines"), QStringLiteral("Errors"), QStringLiteral("Loops"),
                     QStringLiteral("Flags"), QStringLiteral("Agents")});
  hotspots_lay->addWidget(hotspots_table_, 1);

  auto* compare_box = new QWidget(bottom_split);
  auto* compare_lay = new QVBoxLayout(compare_box);
  compare_lay->addWidget(
      section_title(compare_box, QStringLiteral("Before / After & Cross-Agent Comparison")));
  auto* compare_bar = new QHBoxLayout();
  compare_mode_combo_ = new QComboBox(compare_box);
  compare_mode_combo_->addItem(QStringLiteral("Cross-Agent"), QStringLiteral("agents"));
  compare_mode_combo_->addItem(QStringLiteral("Before / After Cutoff"), QStringLiteral("before_after"));
  compare_bar->addWidget(compare_mode_combo_);
  compare_a_combo_ = new QComboBox(compare_box);
  compare_b_combo_ = new QComboBox(compare_box);
  compare_bar->addWidget(compare_a_combo_);
  compare_bar->addWidget(compare_b_combo_);
  cutoff_edit_ = new QLineEdit(compare_box);
  cutoff_edit_->setPlaceholderText(QStringLiteral("cutoff ISO (YYYY-MM-DDTHH:MM:SSZ)"));
  compare_bar->addWidget(cutoff_edit_, 1);
  compare_btn_ = new QPushButton(QStringLiteral("Compare"), compare_box);
  compare_bar->addWidget(compare_btn_);
  compare_lay->addLayout(compare_bar);
  compare_summary_ = new QLabel(compare_box);
  compare_summary_->setWordWrap(true);
  ui::set_caption(compare_summary_, "secondary");
  compare_lay->addWidget(compare_summary_);
  compare_table_ = make_trace_table(
      compare_box, {QStringLiteral("Bucket"), QStringLiteral("Sessions"), QStringLiteral("Tokens"),
                    QStringLiteral("Avg Tokens"), QStringLiteral("Failure %"),
                    QStringLiteral("Loop %"), QStringLiteral("Flags (H/M/L)"),
                    QStringLiteral("Rules (SB/SD/CDM/RL/RS/PR)")});
  compare_lay->addWidget(compare_table_, 1);
  connect(compare_mode_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
    update_compare_inputs();
    load_compare();
  });
  connect(compare_btn_, &QPushButton::clicked, this, [this] { load_compare(); });
  connect(cutoff_edit_, &QLineEdit::returnPressed, this, [this] { load_compare(); });
  root->addWidget(main_split, 1);
  refresh_agent_combos();
  update_compare_inputs();
}

void AgentTracesTab::set_api(ApiClient* api) { api_ = api; }

AgentTracesFilter AgentTracesTab::current_filter() const {
  AgentTracesFilter f;
  f.agent = agent_combo_ ? agent_combo_->currentData().toString().toStdString() : "";
  f.severity = severity_combo_ ? severity_combo_->currentData().toString().toStdString() : "";
  f.worktree = worktree_edit_ ? worktree_edit_->text().trimmed().toStdString() : "";
  f.branch = branch_edit_ ? branch_edit_->text().trimmed().toStdString() : "";
  f.since = since_edit_ ? since_edit_->text().trimmed().toStdString() : "";
  return f;
}

void AgentTracesTab::set_snapshot(const AgentTracesSnapshot& snapshot) {
  snapshot_ = snapshot;
  snapshot_.loaded = true;
  transport_error_.clear();
  refresh_agent_combos();
  render();
}

void AgentTracesTab::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const AgentTracesFilter filter = current_filter();
  const int gen = ++sessions_load_gen_;
  load_sessions_page(filter, kClassroomSessionsPageLimit, 0, gen, true, true);

  const QString hotspots_path = QString::fromStdString(build_agent_traces_hotspots_path(filter));
  api_->get_json(hotspots_path, this, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    parse_agent_traces_hotspots(root, snapshot_);
    render_hotspots();
  });

  load_compare();
#endif
}

void AgentTracesTab::load_sessions_page(const AgentTracesFilter& filter, int limit, int offset,
                                        int gen, bool replace, bool load_selected_events) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString sessions_path =
      QString::fromStdString(build_agent_traces_sessions_path(filter, limit, offset));
  api_->get_json(sessions_path, this, [this, filter, limit, offset, gen, replace,
                                      load_selected_events](const ApiResponse& resp) {
    if (gen != sessions_load_gen_) return;
    if (!resp.ok) {
      if (replace) {
        transport_error_ = QStringLiteral("Agent Traces API unavailable: ") +
                           (resp.error.isEmpty() ? QStringLiteral("unreachable") : resp.error);
        render_banner();
      }
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      if (replace) {
        transport_error_ = QStringLiteral("Agent Traces sessions: invalid JSON");
        render_banner();
      }
      return;
    }
    if (replace) {
      transport_error_.clear();
      parse_agent_traces_sessions(root, snapshot_);
    } else {
      merge_agent_traces_sessions_page(root, snapshot_);
    }
    refresh_agent_combos();
    render_banner();
    render_agent_tiles();
    render_classroom();
    render_sessions();
    emit watch_tiles_updated(watch_tiles());

    const int loaded = static_cast<int>(snapshot_.sessions.size());
    const int next_offset = offset + limit;
    if (snapshot_.total_sessions > loaded && loaded > offset && next_offset < 100000) {
      load_sessions_page(filter, limit, next_offset, gen, false, load_selected_events);
      return;
    }
    finish_sessions_load(load_selected_events);
  });
#else
  (void)filter;
  (void)limit;
  (void)offset;
  (void)gen;
  (void)replace;
  (void)load_selected_events;
#endif
}

void AgentTracesTab::finish_sessions_load(bool load_selected_events) {
  load_classroom_last_events();
  if (load_selected_events && !snapshot_.sessions.empty() &&
      snapshot_.selected_session_id.empty()) {
    load_session_events(snapshot_.sessions.front().session_id);
  }
}

void AgentTracesTab::load_session_events(const std::string& session_id) {
  snapshot_.selected_session_id = session_id;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || session_id.empty()) return;
  const QString path = QString::fromStdString(build_agent_traces_events_path(session_id));
  api_->get_json(path, this, [this, session_id](const ApiResponse& resp) {
    if (!resp.ok) {
      snapshot_.events.clear();
      snapshot_.session_flags.clear();
      render_timeline();
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    parse_agent_traces_events(root, snapshot_);
    apply_events_last_event_at(snapshot_, root, session_id);
    render_timeline();
    render_classroom();
    int64_t listed_count = 0;
    for (const auto& session : snapshot_.sessions) {
      if (session.session_id == session_id) {
        listed_count = session.event_count;
        break;
      }
    }
    // The session list already supplied the timestamp or scheduled its lookup.
    // Only chase a new tail if the timeline has grown since that listing.
    const int64_t total_events = root.int_or("total_events", listed_count);
    if (total_events > listed_count && total_events > static_cast<int64_t>(snapshot_.events.size())) {
      fetch_classroom_session_events(session_id, total_events);
    }
  });
#else
  render_timeline();
#endif
}

void AgentTracesTab::fetch_classroom_session_events(const std::string& session_id,
                                                   int64_t event_count, int offset) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || session_id.empty()) return;
  const int limit = classroom_events_fetch_limit(event_count);
  if (offset < 0) offset = classroom_events_fetch_offset(event_count);
  const QString path =
      QString::fromStdString(build_agent_traces_events_path(session_id, limit, offset));
  api_->get_json(path, this, [this, session_id, event_count, limit, offset](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    const std::string ts = newest_trace_event_ts(root);
    if (!ts.empty()) {
      if (apply_events_last_event_at(snapshot_, root, session_id)) render_classroom();
      return;
    }
    // Last pages of long live sessions can be all empty ts. Walk backward until
    // a timestamped event appears or the first page is reached.
    if (offset > 0) {
      const int prev = classroom_events_previous_offset(offset, limit);
      if (prev < offset) fetch_classroom_session_events(session_id, event_count, prev);
    }
  });
#else
  (void)session_id;
  (void)event_count;
  (void)offset;
#endif
}

void AgentTracesTab::load_classroom_last_events() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  // Older servers omit last_event_at. A supplied timestamp covers the
  // complete session, including events beyond the first timeline page.
  for (const auto& session : snapshot_.sessions) {
    if (session.session_id.empty() || session.event_count <= 0 || !session.last_event_at.empty())
      continue;
    fetch_classroom_session_events(session.session_id, session.event_count);
  }
#endif
}

void AgentTracesTab::load_compare() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const std::string mode = compare_mode_combo_->currentData().toString().toStdString();
  const std::string a = compare_a_combo_->currentData().toString().toStdString();
  const std::string b = compare_b_combo_->currentData().toString().toStdString();
  const std::string cutoff = cutoff_edit_->text().trimmed().toStdString();
  const QString path = QString::fromStdString(
      build_agent_traces_compare_path(current_filter(), mode, a, b, cutoff));
  api_->get_json(path, this, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    parse_agent_traces_compare(root, snapshot_);
    render_compare();
  });
#endif
}

void AgentTracesTab::refresh_agent_combos() {
  std::set<std::string> names = {"claude", "codex", "gemini", "grok", "vibe", "kimi"};
  for (const auto& a : snapshot_.known_agents)
    if (!a.empty()) names.insert(a);
  auto refill = [&](QComboBox* box, const QString& all_label) {
    const QString keep = box->currentData().toString();
    const QSignalBlocker block(box);
    box->clear();
    box->addItem(all_label, QString());
    for (const auto& name : names)
      box->addItem(QString::fromStdString(name), QString::fromStdString(name));
    if (const int idx = box->findData(keep); idx >= 0) box->setCurrentIndex(idx);
  };
  refill(agent_combo_, QStringLiteral("All agents"));
  refill(compare_a_combo_, QStringLiteral("Agent A (all)"));
  refill(compare_b_combo_, QStringLiteral("Agent B (all)"));
}

void AgentTracesTab::update_compare_inputs() {
  const bool cutoff = compare_mode_combo_->currentData().toString() == QStringLiteral("before_after");
  compare_a_combo_->setVisible(!cutoff);
  compare_b_combo_->setVisible(!cutoff);
  cutoff_edit_->setVisible(cutoff);
}

void AgentTracesTab::render() {
  render_banner();
  render_agent_tiles();
  render_classroom();
  render_sessions();
  render_timeline();
  render_hotspots();
  render_compare();
  emit watch_tiles_updated(watch_tiles());
}

void AgentTracesTab::render_sessions() {
  const auto visible = api_ ? snapshot_.sessions
                            : filter_trace_sessions(snapshot_.sessions, current_filter());
  const QSignalBlocker block(sessions_table_);
  sessions_table_->setRowCount(static_cast<int>(visible.size()));
  for (int r = 0; r < static_cast<int>(visible.size()); ++r) {
    const auto& s = visible[static_cast<std::size_t>(r)];
    const char* tone = severity_tone(s.max_severity);
    const char* tint = (s.max_severity == "HIGH" || s.max_severity == "MEDIUM") ? tone : "";
    QString where = QString::fromStdString(s.branch);
    if (!s.worktree.empty()) where += (where.isEmpty() ? QString() : QStringLiteral(" · ")) + QString::fromStdString(s.worktree);
    const TraceStatusPill pill = compute_session_status_pill(s);
    const QString flags_text = s.total_flags > 0
        ? QStringLiteral("%1 (%2H/%3M/%4L)").arg(s.total_flags).arg(s.high_flags).arg(s.medium_flags).arg(s.low_flags)
        : QString::number(0);
    set_table_row(sessions_table_, r,
                  {QString::fromStdString(s.max_severity), QString::fromStdString(s.agent),
                   QString::fromStdString(pill.label), where,
                   QString::fromStdString(s.started_at),
                   QString::fromStdString(format_token_count(s.total_tokens)),
                   QStringLiteral("%1 (%2 err)").arg(s.event_count).arg(s.error_count), flags_text},
                  tone, tint);
    if (auto* pill_item = sessions_table_->item(r, 2); pill_item && !pill.tone.empty()) {
      ui::set_item_tone(sessions_table_, pill_item, pill.tone.c_str());
    }
    if (auto* first = sessions_table_->item(r, 0))
      first->setData(Qt::UserRole, QString::fromStdString(s.session_id));
  }
}

void AgentTracesTab::render_timeline() {
  const QSignalBlocker block(timeline_table_);
  timeline_table_->setRowCount(static_cast<int>(snapshot_.events.size()));
  for (int r = 0; r < static_cast<int>(snapshot_.events.size()); ++r) {
    const auto& ev = snapshot_.events[static_cast<std::size_t>(r)];
    const char* tone = event_highlight_tone(ev);
    QString action = QString::fromStdString(ev.tool_name);
    if (!ev.target_path.empty()) {
      if (!action.isEmpty()) action += QStringLiteral(" · ");
      action += QString::fromStdString(ev.target_path);
    }
    if (!ev.command.empty()) {
      if (!action.isEmpty()) action += QStringLiteral(" · ");
      action += QString::fromStdString(ev.command);
    }
    QString flag_labels;
    for (std::size_t i = 0; i < ev.flags.size(); ++i) {
      if (i > 0) flag_labels += QStringLiteral(", ");
      flag_labels += QString::fromStdString(ev.flags[i].rule_id);
    }
    const QString diff_text = (ev.lines_added || ev.lines_deleted)
                                  ? QStringLiteral("+%1/-%2").arg(ev.lines_added).arg(ev.lines_deleted)
                                  : QStringLiteral("—");
    set_table_row(timeline_table_, r,
                  {QString::number(ev.seq), QString::fromStdString(ev.ts),
                   QString::fromStdString(ev.kind), action,
                   ev.has_exit_code ? QString::number(ev.exit_code) : QStringLiteral("—"),
                   diff_text, flag_labels, QString::fromStdString(ev.summary)},
                  tone, tone);
  }
  update_step_detail();
}

void AgentTracesTab::update_step_detail() {
  const int row = timeline_table_->currentRow();
  if (snapshot_.events.empty()) {
    step_detail_->setPlainText(QString());
    render_artifacts_for_selection();
    return;
  }
  const std::size_t idx =
      (row >= 0 && row < static_cast<int>(snapshot_.events.size())) ? static_cast<std::size_t>(row) : 0;
  step_detail_->setPlainText(QString::fromStdString(format_step_detail(snapshot_.events[idx])));
  render_artifacts_for_selection();
}

void AgentTracesTab::render_hotspots() {
  hotspots_table_->setRowCount(static_cast<int>(snapshot_.hotspots.size()));
  for (int r = 0; r < static_cast<int>(snapshot_.hotspots.size()); ++r) {
    const auto& h = snapshot_.hotspots[static_cast<std::size_t>(r)];
    const char* tone =
        (h.flag_count > 0) ? severity_tone(h.max_severity) : (h.error_count > 0 ? "warn" : "");
    const char* tint = (h.max_severity == "HIGH" || h.max_severity == "MEDIUM") ? tone : "";
    set_table_row(hotspots_table_, r,
                  {QString::fromStdString(h.target_path), QString::number(h.touch_count),
                   QString::number(h.session_count),
                   QStringLiteral("+%1 / -%2").arg(h.lines_added).arg(h.lines_deleted),
                   QString::number(h.error_count), QString::number(h.retry_flag_count),
                   QString::number(h.flag_count), join_strings(h.agents)},
                  tone, tint);
  }
}

void AgentTracesTab::render_compare() {
  compare_table_->setRowCount(static_cast<int>(snapshot_.compare_buckets.size()));
  for (int r = 0; r < static_cast<int>(snapshot_.compare_buckets.size()); ++r) {
    const auto& b = snapshot_.compare_buckets[static_cast<std::size_t>(r)];
    const char* tone = b.high_flags > 0 ? "error" : (b.medium_flags > 0 ? "warn" : "");
    set_table_row(compare_table_, r,
                  {QString::fromStdString(b.label), QString::number(b.session_count),
                   QString::fromStdString(format_token_count(b.total_tokens)),
                   QString::fromStdString(format_token_count(static_cast<int64_t>(b.avg_tokens_per_session))),
                   QString::fromStdString(format_rate_pct(b.failure_rate)),
                   QString::fromStdString(format_rate_pct(b.loop_rate)),
                   QStringLiteral("%1/%2/%3").arg(b.high_flags).arg(b.medium_flags).arg(b.low_flags),
                   QStringLiteral("%1/%2/%3/%4/%5/%6").arg(b.scope_breach_count).arg(b.silent_drop_count)
                       .arg(b.claim_diff_mismatch_count).arg(b.retry_loop_count).arg(b.refusal_or_skip_count)
                       .arg(b.provider_rejection_count)},
                  tone, "");
  }
  if (snapshot_.compare_delta.valid) {
    const auto& d = snapshot_.compare_delta;
    compare_summary_->setText(
        QStringLiteral("Delta (%1 → %2): %3 sessions · %4 tokens · failure Δ %5 · loop Δ %6 · HIGH flags Δ %7")
            .arg(QString::fromStdString(d.from), QString::fromStdString(d.to))
            .arg(d.session_count)
            .arg(QString::fromStdString(format_token_count(d.total_tokens)),
                 QString::fromStdString(format_rate_pct(d.failure_rate)),
                 QString::fromStdString(format_rate_pct(d.loop_rate)))
            .arg(d.high_flags));
  } else {
    compare_summary_->setText(snapshot_.compare_buckets.empty()
        ? QStringLiteral("No comparison buckets available yet.")
        : QStringLiteral("Showing %1 agent buckets (pick Agent A & B or a Cutoff ISO to compute Δ).")
              .arg(static_cast<int>(snapshot_.compare_buckets.size())));
  }
}
}  // namespace rp::dashboard::telemetry
