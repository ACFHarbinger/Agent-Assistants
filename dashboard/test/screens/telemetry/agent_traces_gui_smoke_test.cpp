// Offscreen GUI smoke tests for the native Qt 6 Agent Traces tab (AGENT-TELEMETRY-V1).

#include <QApplication>
#include <QByteArray>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QStandardPaths>
#include <iostream>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include <QNetworkReply>

#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#endif

#include "screens/telemetry/agent_traces_classroom_model.hpp"
#include "screens/telemetry/agent_traces_tab.hpp"
#include "screens/telemetry/telemetry_screen.hpp"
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
             "event_count":6000,"last_event_at":"2026-12-27T04:12:00Z",
             "error_count":1,"max_severity":"HIGH",
             "artifact_count":1,"latest_artifact":"~/RoguePlay-Data/screenshots/codex/fail.png",
             "latest_output":"~/RoguePlay-Data/screenshots/codex/fail.png",
             "status_pill":{"facet":"Tests","state":"1 HIGH flag","label":"Tests | 1 HIGH flag","tone":"error"},
             "flag_counts":{"HIGH":1,"MEDIUM":1,"LOW":0,"total":2}},
            {"session_id":"claude:s1","agent":"claude","model":"opus","worktree":"~/wt/claude",
             "branch":"agent/claude-ui","started_at":"2026-12-27T01:00:00Z","status":"done",
             "input_tokens":1000,"output_tokens":500,"cache_tokens":200,"total_tokens":1700,
             "event_count":0,"error_count":0,"max_severity":"CLEAN",
             "artifact_count":0,"latest_output":"dashboard/src/app/main.cpp",
             "status_pill":{"facet":"Dashboard","state":"Verified","label":"Dashboard | Verified","tone":"ok"},
             "flag_counts":{"HIGH":0,"MEDIUM":0,"LOW":0,"total":0}}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/codex%3As2/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"codex:s2",
          "total_events":6000,
          "flags":[{"flag_id":"f1","rule_id":"SCOPE_BREACH","severity":"HIGH",
                    "title":"Protected path","evidence_json":"{\"path\":\"config/x\"}"}],
          "artifacts":[{"path":"~/RoguePlay-Data/screenshots/codex/fail.png",
                        "display_path":"~/RoguePlay-Data/screenshots/codex/fail.png",
                        "name":"fail.png","exists":true,"tone":"error",
                        "verdict":"FLAGGED [HIGH] SCOPE_BREACH · Protected path",
                        "event_id":"e2","seq":2}],
          "events":[
            {"event_id":"e1","seq":1,"ts":"2026-12-27T04:01:00Z","kind":"prompt","summary":"go",
             "is_error":false,"is_loop":false,"max_flag_severity":"CLEAN","flags":[],"artifacts":[]},
            {"event_id":"e2","seq":2,"ts":"2026-12-27T04:02:00Z","kind":"error","tool_name":"bash",
             "target_path":"config/x","command":"touch config/x","exit_code":2,
             "summary":"scope breach","is_error":true,"is_loop":false,"max_flag_severity":"HIGH",
             "flags":[{"flag_id":"f1","rule_id":"SCOPE_BREACH","severity":"HIGH",
                       "title":"Protected path","evidence_json":"{\"path\":\"config/x\"}"}],
             "artifacts":[{"path":"~/RoguePlay-Data/screenshots/codex/fail.png",
                           "display_path":"~/RoguePlay-Data/screenshots/codex/fail.png",
                           "name":"fail.png","exists":true,"tone":"error",
                           "verdict":"FLAGGED [HIGH] SCOPE_BREACH · Protected path",
                           "event_id":"e2","seq":2}]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/claude%3As1/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"claude:s1",
          "flags":[],"artifacts":[],
          "events":[
            {"event_id":"c1","seq":1,"ts":"2026-12-27T01:05:00Z","kind":"prompt","summary":"ui",
             "is_error":false,"is_loop":false,"max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  // Minimal valid 1x1 PNG served by FakeControl for inline visual artifact preview.
  static const unsigned char kPng1x1[] = {
      0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
      0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
      0x00, 0x90, 0x77, 0x53, 0xDE, 0x00, 0x00, 0x00, 0x0C, 0x49, 0x44, 0x41, 0x54, 0x78,
      0x9C, 0x63, 0x60, 0x60, 0x60, 0x00, 0x00, 0x00, 0x04, 0x00, 0x01, 0xF6, 0x17, 0x38,
      0x55, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
  control.reply(
      "GET /api/telemetry/agent-traces/artifact?path=~%2FRoguePlay-Data%2Fscreenshots%2Fcodex%2Ffail.png",
      200, QByteArray(reinterpret_cast<const char*>(kPng1x1), sizeof(kPng1x1)));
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
  check(control.count("GET", "/api/telemetry/agent-traces/sessions/codex%3As2/events?limit=5000&offset=1000") == 0,
        "server timestamp covers long sessions without a second event request");
  check(control.count("GET", "/api/telemetry/agent-traces/sessions/claude%3As1/events?limit=1000") == 0,
        "an empty session needs no event lookup");
  check(tab.hotspots_table()->rowCount() == 1, "hotspots table populated");
  check(tab.compare_table()->rowCount() == 1, "compare table populated");

  tab.timeline_table()->selectRow(1);
  pump_until_settled(*api);
  check(tab.step_detail()->toPlainText().contains("SCOPE_BREACH"), "step detail shows flag");
  check(tab.rendered_agent_tiles() == 2, "agent summary tiles rendered");
  check(tab.rendered_artifact_cards() == 1, "inline visual artifact card rendered");

  // Clicking the artifact thumbnail opens a preview dialog cleanly.
  auto* thumb = tab.artifacts_strip()->findChild<QPushButton*>();
  check(thumb != nullptr, "artifact thumbnail button present");
  if (thumb) {
    thumb->click();
    QApplication::processEvents();
    auto* dlg = tab.findChild<QDialog*>();
    check(dlg != nullptr && dlg->isVisible(), "artifact preview dialog opened");
    if (dlg) dlg->close();
  }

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
void test_classroom_pin_shaped_live_fetch() {
  using namespace rp::dashboard::telemetry;
  rp::dashboard::test::FakeControl control;
  control.reply(
      "GET /api/telemetry/agent-traces/sessions?limit=100", 200,
      R"({"db_exists":true,"schema_ready":true,"total":101,"agents":["codex","grok"],
          "sessions":[
            {"session_id":"codex:full","agent":"codex","model":"gpt-6",
             "worktree":"/home/user/Repositories/Repo/Project-Rogue-Play",
             "branch":"agent/codex","started_at":"2026-12-31T14:00:00Z",
             "ended_at":"2026-12-31T14:50:00Z","event_count":24789,
             "max_severity":"CLEAN","latest_output":"codex full path"}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions?limit=100&offset=100", 200,
      R"({"db_exists":true,"schema_ready":true,"total":101,"agents":["codex","grok"],
          "sessions":[
            {"session_id":"grok:latest","agent":"grok","model":"grok",
             "worktree":"Project-Rogue-Play","branch":"agent/grok",
             "started_at":"","ended_at":"2026-12-31T14:58:00Z","event_count":12,
             "max_severity":"CLEAN","latest_output":"latest grok"}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/codex%3Afull/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"codex:full",
          "total_events":24789,"flags":[],"artifacts":[],
          "events":[{"event_id":"c1","seq":1,"ts":"2026-12-22T00:15:55Z","kind":"prompt",
                     "summary":"old","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/codex%3Afull/events?limit=5000&offset=19789", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"codex:full",
          "total_events":24789,"flags":[],"artifacts":[],
          "events":[{"event_id":"c9","seq":24789,"ts":"2026-12-31T14:57:00Z","kind":"prompt",
                     "summary":"latest","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Alatest/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:latest",
          "total_events":12,"flags":[],"artifacts":[],
          "events":[{"event_id":"g1","seq":12,"ts":"2026-12-31T14:58:00Z","kind":"prompt",
                     "summary":"now","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/hotspots?limit=50", 200,
      R"({"db_exists":true,"schema_ready":true,"total":0,"hotspots":[]})");
  control.reply(
      "GET /api/telemetry/agent-traces/compare", 200,
      R"({"db_exists":true,"schema_ready":true,"mode":"agents","buckets":[]})");

  QObject holder;
  rp::dashboard::ApiClient* api = control.make_client(&holder);
  AgentTracesTab tab;
  tab.set_api(api);
  tab.set_classroom_now_unix(*parse_iso8601_utc("2026-12-31T15:00:00Z"));
  tab.set_classroom_mode(true);
  tab.resize(1300, 820);
  tab.show();
  tab.reload();
  pump_until_settled(*api);

  check(tab.snapshot().sessions.size() == 2, "classroom reload pages past the first sessions window");
  check(tab.classroom_desk_count() == 2, "paged latest sessions both get desks");
  auto* grok = tab.classroom_view()->desk_for("grok");
  auto* codex = tab.classroom_view()->desk_for("codex");
  check(grok != nullptr, "null started_at latest grok session desks after paging");
  check(codex != nullptr, "full-path codex session desks");
  const auto rooms = compute_classroom_rooms(tab.snapshot(),
                                             *parse_iso8601_utc("2026-12-31T15:00:00Z"));
  check(rooms.size() == 1 && rooms[0].title == "Project-Rogue-Play",
        "bare and full worktree titles share one live room");
  const TraceSessionRow* codex_row = nullptr;
  for (const auto& session : tab.snapshot().sessions) {
    if (session.session_id == "codex:full") codex_row = &session;
  }
  check(codex_row && codex_row->last_event_at == "2026-12-31T14:57:00Z",
        "long session last_event_at comes from the last events page");
  check(control.count("GET", "/api/telemetry/agent-traces/sessions?limit=100&offset=100") == 1,
        "sessions offset page requested");
  check(control.count("GET",
                      "/api/telemetry/agent-traces/sessions/codex%3Afull/events?limit=5000&offset=19789") >= 1,
        "last events page requested for the long session");
}
void test_classroom_empty_ts_last_page_walks_back() {
  using namespace rp::dashboard::telemetry;
  rp::dashboard::test::FakeControl control;
  control.reply(
      "GET /api/telemetry/agent-traces/sessions?limit=100", 200,
      R"({"db_exists":true,"schema_ready":true,"total":1,"agents":["grok"],
          "sessions":[
            {"session_id":"grok:c919","agent":"grok","model":"grok",
             "worktree":"~/.grok/worktrees/repo-project-rogue-play/subagent-01a1b3f6-cd3d-7ea3-8ba7-100c4c6bea9c/",
             "branch":"agent/grok","started_at":"2026-12-30T00:39:44.631Z",
             "ended_at":"","event_count":18191,
             "max_severity":"CLEAN","latest_output":"long grok session"}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:c919",
          "total_events":18191,"flags":[],"artifacts":[],
          "events":[{"event_id":"e1","seq":1,"ts":"","kind":"prompt",
                     "summary":"early empty","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=13191", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:c919",
          "total_events":18191,"flags":[],"artifacts":[],
          "events":[{"event_id":"e9","seq":18191,"ts":"","kind":"prompt",
                     "summary":"last empty","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=8191", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:c919",
          "total_events":18191,"flags":[],"artifacts":[],
          "events":[{"event_id":"e8","seq":13190,"ts":"","kind":"prompt",
                     "summary":"mid empty","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=3191", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:c919",
          "total_events":18191,"flags":[],"artifacts":[],
          "events":[{"event_id":"e7","seq":8190,"ts":"2026-12-30T01:41:51.554Z","kind":"prompt",
                     "summary":"last timestamped","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/hotspots?limit=50", 200,
      R"({"db_exists":true,"schema_ready":true,"total":0,"hotspots":[]})");
  control.reply(
      "GET /api/telemetry/agent-traces/compare", 200,
      R"({"db_exists":true,"schema_ready":true,"mode":"agents","buckets":[]})");

  QObject holder;
  rp::dashboard::ApiClient* api = control.make_client(&holder);
  AgentTracesTab tab;
  tab.set_api(api);
  tab.set_classroom_now_unix(*parse_iso8601_utc("2026-12-30T02:00:00Z"));
  tab.set_classroom_mode(true);
  tab.resize(1300, 820);
  tab.show();
  tab.reload();
  pump_until_settled(*api);

  const TraceSessionRow* grok_row = nullptr;
  for (const auto& session : tab.snapshot().sessions) {
    if (session.session_id == "grok:c919") grok_row = &session;
  }
  check(grok_row && grok_row->last_event_at == "2026-12-30T01:41:51.554Z",
        "empty-ts last page fills last_event_at from an earlier timestamped page");
  check(control.count("GET",
                      "/api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=13191") >= 1,
        "empty-ts last events page requested");
  check(control.count("GET",
                      "/api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=8191") >= 1,
        "walk-back requested the previous empty-ts page");
  check(control.count("GET",
                      "/api/telemetry/agent-traces/sessions/grok%3Ac919/events?limit=5000&offset=3191") >= 1,
        "walk-back requested the earlier timestamped page");
  const auto rooms = compute_classroom_rooms(tab.snapshot(),
                                             *parse_iso8601_utc("2026-12-30T02:00:00Z"));
  check(rooms.size() == 1 && rooms[0].title == "repo-project-rogue-play",
        "live grok worktree desks share the repo folder room");
  auto* grok = tab.classroom_view()->desk_for("grok");
  check(grok != nullptr, "long grok session still desks after walk-back");
  if (grok) {
    check(grok->desk().last_event_at == "2026-12-30T01:41:51.554Z",
          "desk age stamp is the earlier timestamp, not started_at");
  }
}
void test_classroom_empty_stamp_and_redacted_paths() {
  using namespace rp::dashboard::telemetry;
  rp::dashboard::test::FakeControl control;
  control.reply(
      "GET /api/telemetry/agent-traces/sessions?limit=100", 200,
      R"({"db_exists":true,"schema_ready":true,"total":4,"agents":["codex","grok","kimi"],
          "sessions":[
            {"session_id":"grok:dated","agent":"grok","model":"grok",
             "worktree":"Project-Rogue-Play","branch":"agent/grok-old",
             "started_at":"2026-12-31T14:00:00Z","ended_at":"2026-12-31T14:10:00Z",
             "event_count":4,"max_severity":"CLEAN","latest_output":"older dated session"},
            {"session_id":"grok:empty","agent":"grok","model":"grok",
             "worktree":"~/Repositories/Repo/Project-Rogue-Play","branch":"agent/grok",
             "started_at":"","ended_at":"","event_count":3,
             "max_severity":"CLEAN","latest_output":"empty stamp newer events"},
            {"session_id":"codex:full","agent":"codex","model":"gpt-6",
             "worktree":"/home/user/Repositories/Repo/Project-Rogue-Play",
             "branch":"agent/codex","started_at":"2026-12-31T14:20:00Z",
             "ended_at":"2026-12-31T14:40:00Z","event_count":2,
             "max_severity":"CLEAN","latest_output":"codex full path"},
            {"session_id":"kimi:bare","agent":"kimi","model":"kimi-code",
             "worktree":"Project-Rogue-Play","branch":"agent/kimi",
             "started_at":"2026-12-31T14:15:00Z","ended_at":"2026-12-31T14:30:00Z",
             "event_count":1,"max_severity":"CLEAN","latest_output":"kimi bare"}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Adated/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:dated",
          "total_events":4,"flags":[],"artifacts":[],
          "events":[{"event_id":"d1","seq":4,"ts":"2026-12-31T14:10:00Z","kind":"prompt",
                     "summary":"old","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/grok%3Aempty/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"grok:empty",
          "total_events":3,"flags":[],"artifacts":[],
          "events":[{"event_id":"e1","seq":3,"ts":"2026-12-31T14:59:00Z","kind":"prompt",
                     "summary":"now","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/codex%3Afull/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"codex:full",
          "total_events":2,"flags":[],"artifacts":[],
          "events":[{"event_id":"c1","seq":2,"ts":"2026-12-31T14:40:00Z","kind":"prompt",
                     "summary":"codex","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/sessions/kimi%3Abare/events?limit=1000", 200,
      R"({"db_exists":true,"schema_ready":true,"found":true,"session_id":"kimi:bare",
          "total_events":1,"flags":[],"artifacts":[],
          "events":[{"event_id":"k1","seq":1,"ts":"2026-12-31T14:30:00Z","kind":"prompt",
                     "summary":"kimi","is_error":false,"is_loop":false,
                     "max_flag_severity":"CLEAN","flags":[],"artifacts":[]}]})");
  control.reply(
      "GET /api/telemetry/agent-traces/hotspots?limit=50", 200,
      R"({"db_exists":true,"schema_ready":true,"total":0,"hotspots":[]})");
  control.reply(
      "GET /api/telemetry/agent-traces/compare", 200,
      R"({"db_exists":true,"schema_ready":true,"mode":"agents","buckets":[]})");

  QObject holder;
  rp::dashboard::ApiClient* api = control.make_client(&holder);
  AgentTracesTab tab;
  tab.set_api(api);
  tab.set_classroom_now_unix(*parse_iso8601_utc("2026-12-31T15:00:00Z"));
  tab.set_classroom_mode(true);
  tab.resize(1300, 820);
  tab.show();
  tab.reload();
  pump_until_settled(*api);

  check(control.count("GET",
                      "/api/telemetry/agent-traces/sessions/grok%3Aempty/events?limit=1000") >= 1,
        "empty-stamp session still gets a last-events fetch");
  auto* grok = tab.classroom_view()->desk_for("grok");
  check(grok != nullptr, "grok classroom desk present after last-event fill");
  if (grok) {
    check(grok->desk().tile.session_id == "grok:empty",
          "empty-stamp session wins after last-event fill");
  }
  const auto rooms = compute_classroom_rooms(tab.snapshot(),
                                             *parse_iso8601_utc("2026-12-31T15:00:00Z"));
  check(rooms.size() == 1 && rooms[0].title == "Project-Rogue-Play",
        "~/ bare and full worktree paths share one live room");
  check(tab.classroom_desk_count() == 3, "redacted-path live fixture keeps one desk per agent");
}
#else
void test_live_roundtrip_and_close_while_pending() {}
void test_classroom_pin_shaped_live_fetch() {}
void test_classroom_empty_ts_last_page_walks_back() {}
void test_classroom_empty_stamp_and_redacted_paths() {}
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
  test_classroom_pin_shaped_live_fetch();
  test_classroom_empty_ts_last_page_walks_back();
  test_classroom_empty_stamp_and_redacted_paths();

  // --- v1.1: Pinned live watch strip persists across TelemetryWidget tabs ---
  {
    TelemetryWidget screen;
    screen.resize(1360, 860);
    screen.show();
    check(!screen.pinned_watch_strip()->isVisible(), "watch strip hidden with 0 pins");

    AgentTracesSnapshot snap;
    snap.db_exists = true;
    snap.schema_ready = true;
    TraceSessionRow s1;
    s1.session_id = "claude:s1";
    s1.agent = "claude";
    s1.branch = "agent/claude-ui";
    s1.status = "done";
    s1.status_pill = {"Dashboard", "Verified", "Dashboard | Verified", "ok"};
    s1.latest_output = "dashboard/src/app/main.cpp";
    TraceSessionRow s2;
    s2.session_id = "gemini:s2";
    s2.agent = "gemini";
    s2.branch = "agent/gemini-2-telemetry-v11";
    s2.status = "done";
    s2.status_pill = {"Project files", "Captured", "Project files | Captured", "ok"};
    s2.artifact_count = 1;
    s2.latest_artifact = "~/RoguePlay-Data/screenshots/gemini-2/preview.png";
    s2.latest_output = s2.latest_artifact;
    snap.sessions = {s2, s1};
    TraceArtifactRef art;
    art.path = s2.latest_artifact;
    art.display_path = s2.latest_artifact;
    art.name = "preview.png";
    art.verdict = "PASS · exit 0 · Captured offscreen UI render";
    art.tone = "ok";
    art.exists = true;
    snap.session_artifacts = {art};
    screen.agent_traces_tab()->set_snapshot(snap);

    screen.agent_traces_tab()->toggle_pin_agent("gemini");
    screen.agent_traces_tab()->toggle_pin_agent("claude");
    QApplication::processEvents();
    check(screen.pinned_watch_strip()->isVisible(), "watch strip visible with 2 pinned agents");
    check(screen.pinned_watch_strip()->tile_count() == 2, "watch strip shows 2 tiles");

    // Switch away to Overview tab: watch strip must remain visible.
    screen.tabs()->setCurrentIndex(0);
    QApplication::processEvents();
    check(screen.pinned_watch_strip()->isVisible(), "watch strip stays visible on Overview tab");

    // One-click Jump switches back to Agent Traces tab and selects the pinned session.
    auto* jump = screen.pinned_watch_strip()->jump_button_for("gemini");
    check(jump != nullptr, "jump button present for pinned gemini tile");
    if (jump) {
      jump->click();
      QApplication::processEvents();
    }
    check(screen.tabs()->currentWidget() == screen.agent_traces_tab(),
          "Jump switched to Agent Traces tab");
    check(screen.agent_traces_tab()->snapshot().selected_session_id == "gemini:s2",
          "Jump selected pinned session");

    // Capture external offscreen verification PNG when requested via env var.
    const QByteArray capture_out = qgetenv("RP_AGENT_TRACES_CAPTURE_PNG");
    if (!capture_out.isEmpty()) {
      screen.repaint();
      QApplication::processEvents();
      check(screen.export_png(QString::fromUtf8(capture_out)), "exported verification PNG");
    }

    // Unpin one agent and verify tile count drops to 1.
    auto* unpin = screen.pinned_watch_strip()->unpin_button_for("claude");
    if (unpin) {
      unpin->click();
      QApplication::processEvents();
    }
    check(screen.pinned_watch_strip()->tile_count() == 1, "Unpin removed claude tile");
  }

  // --- Classroom view mode, toggle beside the watch strip --------------------
  {
    TelemetryWidget screen;
    screen.resize(1360, 860);
    screen.show();
    check(screen.classroom_toggle() != nullptr, "classroom toggle present");
    check(!screen.classroom_toggle()->isChecked(), "classroom toggle starts off");
    check(!screen.agent_traces_tab()->classroom_mode(), "classroom mode starts off");

    AgentTracesSnapshot snap;
    snap.db_exists = true;
    snap.schema_ready = true;
    TraceSessionRow s1;
    s1.session_id = "codex:class";
    s1.agent = "codex";
    s1.model = "gpt-6";
    s1.worktree = "Project-Rogue-Play";
    s1.branch = "agent/codex";
    s1.started_at = "2026-12-31T14:50:00Z";
    s1.last_event_at = "2026-12-31T14:58:00Z";
    s1.event_count = 7;
    s1.max_severity = "CLEAN";
    s1.latest_output = "working on classroom\nsecond line\nthird line";
    s1.has_context_fill = false;
    snap.sessions = {s1};
    screen.agent_traces_tab()->set_classroom_now_unix(
        *rp::dashboard::telemetry::parse_iso8601_utc("2026-12-31T15:00:00Z"));
    screen.agent_traces_tab()->set_snapshot(snap);

    screen.classroom_toggle()->click();
    QApplication::processEvents();
    check(screen.classroom_toggle()->isChecked(), "classroom toggle switched on");
    check(screen.tabs()->currentWidget() == screen.agent_traces_tab(),
          "classroom toggle opens Agent Traces");
    check(screen.agent_traces_tab()->classroom_mode(), "classroom mode enabled");
    check(screen.agent_traces_tab()->classroom_view()->isVisible(), "classroom view visible");
    check(screen.agent_traces_tab()->classroom_desk_count() == 1, "classroom shows one desk");
    auto* desk = screen.agent_traces_tab()->classroom_view()->desk_for("codex");
    check(desk != nullptr, "codex classroom desk present");
    if (desk) {
      check(desk->speech_label()->text().contains("working on classroom"), "desk speech shown");
      check(!desk->speech_label()->text().contains("third line"), "desk speech trimmed to two lines");
      check(desk->speech_label()->maximumHeight() <= desk->speech_label()->fontMetrics().lineSpacing() * 2,
            "desk speech capped at two visual lines");
      check(!desk->fill_bar()->isVisible(), "fill bar hidden when context_fill absent");
    }
    screen.agent_traces_tab()->set_snapshot(snap);
    QApplication::processEvents();
    check(screen.agent_traces_tab()->classroom_mode(), "classroom mode stays on after render");
    check(screen.agent_traces_tab()->classroom_view()->isVisible(),
          "classroom view stays visible after render");
    check(!screen.agent_traces_tab()->agent_tiles_strip()->isVisible(),
          "agent tile strip stays hidden while classroom is on");

    screen.classroom_toggle()->click();
    QApplication::processEvents();
    check(!screen.agent_traces_tab()->classroom_mode(), "classroom toggle switched off");

    s1.latest_output =
        "This classroom speech is a single long line that must wrap onto a second "
        "line and then stop before a third visual line appears in the desk bubble.";
    screen.agent_traces_tab()->set_snapshot(snap);
    screen.classroom_toggle()->click();
    QApplication::processEvents();
    desk = screen.agent_traces_tab()->classroom_view()->desk_for("codex");
    check(desk != nullptr, "codex classroom desk present for long speech");
    if (desk) {
      const QString speech = desk->speech_label()->text();
      check(speech.contains(QLatin1Char('\n')), "long single-line speech wraps to two lines");
      check(speech.count(QLatin1Char('\n')) <= 1, "long single-line speech stays at most two lines");
      check(!speech.contains("third visual line"), "overflowing single-line speech is trimmed");
      check(desk->speech_label()->maximumHeight() <=
                desk->speech_label()->fontMetrics().lineSpacing() * 2,
            "long speech label stays capped at two visual lines");
    }
  }

  if (failures == 0) std::cout << "agent_traces_gui_smoke_test: all passed\n";
  return failures == 0 ? 0 : 1;
}
