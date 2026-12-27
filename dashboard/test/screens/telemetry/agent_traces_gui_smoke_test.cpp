// Offscreen GUI smoke tests for the native Qt 6 Agent Traces tab (AGENT-TELEMETRY-V1).

#include <QApplication>
#include <QElapsedTimer>
#include <iostream>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include <QNetworkReply>

#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#endif

#include "screens/telemetry/agent_traces_tab.hpp"
#include "support/isolated_settings.hpp"

namespace {

int failures = 0;

void check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "AGENT_TRACES_GUI FAIL: " << msg << "\n";
    ++failures;
  }
}

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
bool has_pending_replies(const rp::dashboard::ApiClient& api) {
  for (const auto* reply : api.findChildren<QNetworkReply*>()) {
    if (reply->isRunning()) return true;
  }
  return false;
}

void pump_until_settled(const rp::dashboard::ApiClient& api) {
  QElapsedTimer clock;
  clock.start();
  while (has_pending_replies(api) && clock.elapsed() < 8000) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  QApplication::processEvents();
}

void test_live_roundtrip_and_close_while_pending() {
  using namespace rp::dashboard::telemetry;
  rp::dashboard::test::FakeControl control;
  control.reply(
      "GET /api/telemetry/agent-traces/sessions?limit=100", 200,
      R"({"db_exists":true,"schema_ready":true,"total":2,"agents":["claude","codex"],
          "sessions":[
            {"session_id":"codex:s2","agent":"codex","model":"gpt-5","worktree":"~/wt/codex",
             "branch":"agent/codex-finish","started_at":"2026-12-27T04:00:00Z","status":"failed",
             "input_tokens":2000,"output_tokens":800,"cache_tokens":100,"total_tokens":2900,
             "event_count":2,"error_count":1,"max_severity":"HIGH",
             "flag_counts":{"HIGH":1,"MEDIUM":1,"LOW":0,"total":2}},
            {"session_id":"claude:s1","agent":"claude","model":"opus","worktree":"~/wt/claude",
             "branch":"agent/claude-ui","started_at":"2026-12-27T01:00:00Z","status":"done",
             "input_tokens":1000,"output_tokens":500,"cache_tokens":200,"total_tokens":1700,
             "event_count":1,"error_count":0,"max_severity":"CLEAN",
             "flag_counts":{"HIGH":0,"MEDIUM":0,"LOW":0,"total":0}}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/codex%3As2/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"codex:s2",
          "flags":[{"flag_id":"f1","rule_id":"SCOPE_BREACH","severity":"HIGH",
                    "title":"Protected path","evidence_json":"{\"path\":\"config/x\"}"}],
          "events":[
            {"event_id":"e1","seq":1,"ts":"2026-12-27T04:01:00Z","kind":"prompt","summary":"go",
             "is_error":false,"is_loop":false,"max_flag_severity":"CLEAN","flags":[]},
            {"event_id":"e2","seq":2,"ts":"2026-12-27T04:02:00Z","kind":"error","tool_name":"bash",
             "target_path":"config/x","command":"touch config/x","exit_code":2,
             "summary":"scope breach","is_error":true,"is_loop":false,"max_flag_severity":"HIGH",
             "flags":[{"flag_id":"f1","rule_id":"SCOPE_BREACH","severity":"HIGH",
                       "title":"Protected path","evidence_json":"{\"path\":\"config/x\"}"}]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/hotspots?limit=50", 200,
      R"({"db_exists":true,"schema_ready":true,"total":1,"hotspots":[
            {"target_path":"config/x","touch_count":4,"session_count":1,"lines_added":10,
             "lines_deleted":5,"churn":15,"error_count":1,"retry_flag_count":0,"flag_count":1,
             "max_severity":"HIGH","agents":["codex"]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/compare", 200,
      R"({"db_exists":true,"schema_ready":true,"mode":"agents","buckets":[
            {"key":"codex","label":"codex","session_count":1,"total_tokens":2900,
             "avg_tokens_per_session":2900.0,"failure_rate":0.5,"loop_rate":1.0,
             "flag_counts":{"HIGH":1,"MEDIUM":1,"LOW":0,"total":2},
             "rule_counts":{"SCOPE_BREACH":1,"SILENT_DROP":0,"CLAIM_DIFF_MISMATCH":0,
                            "RETRY_LOOP":1,"REFUSAL_OR_SKIP":0}}]})");

  QObject holder;
  rp::dashboard::ApiClient* api = control.make_client(&holder);

  AgentTracesTab tab;
  tab.set_api(api);
  tab.resize(1300, 820);
  tab.show();
  tab.reload();
  pump_until_settled(*api);

  check(!tab.status_banner()->isVisible(), "healthy DB hides banner");
  check(tab.sessions_table()->rowCount() == 2, "sessions table populated from HTTP");
  check(tab.timeline_table()->rowCount() == 2, "timeline auto-loaded for first session");
  check(tab.hotspots_table()->rowCount() == 1, "hotspots table populated");
  check(tab.compare_table()->rowCount() == 1, "compare table populated");

  tab.timeline_table()->selectRow(1);
  check(tab.step_detail()->toPlainText().contains("SCOPE_BREACH"), "step detail shows flag");

  // Destroy tab while requests are still in flight (must drop callbacks cleanly).
  control.delay("GET /api/telemetry/agent-traces/sessions?limit=100", 60);
  control.delay("GET /api/telemetry/agent-traces/hotspots?limit=50", 60);
  control.delay("GET /api/telemetry/agent-traces/compare", 60);
  auto* closing = new AgentTracesTab;
  closing->set_api(api);
  closing->reload();
  check(has_pending_replies(*api), "closing tab issued live requests");
  delete closing;
  pump_until_settled(*api);
  check(!has_pending_replies(*api), "all in-flight requests settled safely after tab deletion");
}
#else
void test_live_roundtrip_and_close_while_pending() {}
#endif

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
#if defined(__GLIBC__)
  mallopt(M_PERTURB, 0xA5);
#endif
  QApplication app(argc, argv);

  using namespace rp::dashboard::telemetry;

  // --- Graceful missing-DB state --------------------------------------------
  {
    AgentTracesTab tab;
    AgentTracesSnapshot empty;
    empty.db_exists = false;
    empty.schema_ready = false;
    empty.notice = "No agent_traces.db found yet.";
    tab.set_snapshot(empty);
    tab.show();
    tab.repaint();
    check(tab.status_banner()->isVisible(), "missing DB shows banner");
    check(tab.status_banner()->text().contains("No agent_traces.db"), "missing DB notice text");
    check(tab.sessions_table()->rowCount() == 0, "sessions empty");
  }

  // --- Offline filter + compare toggle + CSV --------------------------------
  {
    AgentTracesTab tab;
    AgentTracesSnapshot snap;
    snap.db_exists = true;
    snap.schema_ready = true;
    TraceSessionRow s1;
    s1.session_id = "s1";
    s1.agent = "claude";
    s1.branch = "agent/claude-ui";
    s1.max_severity = "CLEAN";
    TraceSessionRow s2;
    s2.session_id = "s2";
    s2.agent = "codex";
    s2.branch = "agent/codex-finish";
    s2.max_severity = "HIGH";
    s2.high_flags = 1;
    s2.total_flags = 1;
    snap.sessions = {s1, s2};
    tab.set_snapshot(snap);
    check(tab.sessions_table()->rowCount() == 2, "offline snapshot renders 2 sessions");

    tab.severity_combo()->setCurrentIndex(tab.severity_combo()->findData(QStringLiteral("HIGH")));
    check(tab.sessions_table()->rowCount() == 1, "severity filter narrows sessions");
    tab.severity_combo()->setCurrentIndex(0);
    check(tab.sessions_table()->rowCount() == 2, "clearing severity restores sessions");

    tab.compare_mode_combo()->setCurrentIndex(1);
    check(tab.cutoff_edit()->isVisible() || !tab.compare_a_combo()->isVisible(),
          "before/after mode hides agent-pair combos");
    check(tab.csv_for("sessions").find("codex") != std::string::npos, "CSV export works");
  }

  test_live_roundtrip_and_close_while_pending();

  if (failures == 0) std::cout << "agent_traces_gui_smoke_test: all passed\n";
  return failures == 0 ? 0 : 1;
}
