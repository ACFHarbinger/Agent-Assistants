// Offscreen GUI smoke for the native 4-tab Agent Bus screen.

#include <QApplication>
#include <iostream>
#include <string>

#include "screens/bus/bus_row_style.hpp"
#include "screens/bus/bus_screen.hpp"
#include "screens/bus/register.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::bus::create_bus_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "bus", "descriptor id");
  check(screen->descriptor().label == "Agent Bus & Questions", "descriptor label");
  check(screen->descriptor().group == "Command & Telemetry", "descriptor group");
  check(screen->descriptor().summary.find("Questions waiting on Cross") != std::string::npos,
        "descriptor summary mentions questions waiting on Cross");
  check(screen->descriptor().summary.find("claims & GPU slots") != std::string::npos,
        "descriptor summary mentions claims & GPU slots");
  check(screen->widget() != nullptr, "widget exists");

  auto* bus_screen = dynamic_cast<rp::dashboard::bus::BusScreen*>(screen.get());
  check(bus_screen != nullptr, "screen type");
  auto* widget = dynamic_cast<rp::dashboard::bus::BusWidget*>(screen->widget());
  check(widget != nullptr, "widget type");
  if (widget) {
    check(widget->refresh_button() && widget->refresh_button()->text() == "Refresh",
          "refresh button");
    check(widget->tabs() && widget->tabs()->count() == 4, "4 tabs");
    check(widget->tabs()->tabText(0) == "Board", "tab 0 Board");
    check(widget->tabs()->tabText(1) == "Waiting on Cross", "tab 1 Waiting on Cross");
    check(widget->tabs()->tabText(2) == "Claims & GPU", "tab 2 Claims & GPU");
    check(widget->tabs()->tabText(3) == "Raw Feed", "tab 3 Raw Feed");
    check(widget->claims_table()->rowCount() == 0, "empty before load");

    // Tab 2: Claims & GPU
    rp::dashboard::bus::Report report;
    report.bus_path_name = "events.jsonl";
    report.posts = 12;
    rp::dashboard::bus::Claim fresh;
    fresh.agent = "claude";
    fresh.title = "Lane 6";
    fresh.ts = "2026-12-02T11:00";
    fresh.age_minutes = 30;
    rp::dashboard::bus::Claim old = fresh;
    old.agent = "rogueplay";
    old.title = "_agent_x";
    old.gpu_slot_ids = {0};
    old.age_minutes = 300;
    old.stale = true;
    report.open_claims = {fresh, old};
    report.stale = {old};
    rp::dashboard::bus::GpuSlot held;
    held.slot = 0;
    held.held = true;
    held.holder = "rogueplay";
    held.stale = true;
    rp::dashboard::bus::GpuSlot free_slot;
    free_slot.slot = 1;
    report.gpu_slots = {held, free_slot};
    widget->set_report(report);

    check(widget->claims_table()->rowCount() == 2, "two claim rows");
    check(widget->gpu_table()->rowCount() == 2, "two slot rows");
    check(widget->gpu_table()->item(0, 1)->text() == "held", "slot 0 held");
    check(widget->gpu_table()->item(1, 1)->text() == "free", "slot 1 free");
    check(widget->claims_table()->item(1, 0)->data(Qt::AccessibleTextRole).toString().startsWith(
              "STALE"),
          "stale row announced");
    check(!widget->claims_table()->item(0, 1)->text().contains("STALE"), "fresh not stale");
    // Agent fills (lane D1): claude orange with black text, rogueplay teal.
    check(widget->claims_table()->item(0, 4)->background().color() == QColor("#E8833A"),
          "claude row fill");
    check(widget->claims_table()->item(0, 4)->foreground().color() == QColor("#000000"),
          "claude row text");
    // Stale keeps its fill and is tagged for the red edge + STALE badge, not repainted.
    check(widget->claims_table()->item(1, 4)->background().color() == QColor("#1F9E94"),
          "stale row keeps its agent fill");
    check(widget->claims_table()->item(1, 0)->data(rp::dashboard::bus::kStaleRole).toBool(),
          "stale row tagged");
    check(!widget->claims_table()->item(0, 0)->data(rp::dashboard::bus::kStaleRole).toBool(),
          "fresh row not tagged");
    check(dynamic_cast<rp::dashboard::bus::StaleRowDelegate*>(
              widget->claims_table()->itemDelegate()) != nullptr,
          "stale delegate installed");
    check(widget->gpu_table()->item(0, 2)->background().color() == QColor("#1F9E94") &&
              widget->gpu_table()->item(0, 0)->data(rp::dashboard::bus::kStaleRole).toBool(),
          "held stale slot: holder fill + stale tag");
    check(widget->gpu_table()->item(1, 2)->background().style() == Qt::NoBrush,
          "free slot keeps theme background");
    check(widget->summary_label()->text().contains("2 open claims, 1 stale"), "summary text");

    // Tab 0: Board is the kanban; /bus/board only feeds the summary line.
    check(widget->kanban() != nullptr, "board tab is the kanban");
    rp::dashboard::bus::BoardReport board;
    board.bus_path_name = "events.jsonl";
    board.posts = 12;
    board.items = {
        {"T-0412", "Bus Phase 3", "in_progress", "gemini-3", "gemini-1", "2026-12-09T17:30:00Z",
         "agent/gemini-3-bus-ui", "ev-009"},
        {"T-0413", "Provenance credits", "review", "claude", "claude", "2026-12-09T17:24:00Z",
         "agent/claude-provenance", "ev-008"},
    };
    widget->set_board_report(board);
    check(widget->summary_label()->text().contains("2 tasks (1 in_progress, 1 review)"),
          "board summary in header");

    // Tab 1: Waiting on Cross + option button answer in place + signal + focus_questions_tab
    int widget_sig_count = 0;
    int screen_sig_count = 0;
    int last_sig_waiting = -1;
    QString last_sig_id;
    QString last_sig_title;
    QString last_sig_from;
    QObject::connect(widget, &rp::dashboard::bus::BusWidget::questions_waiting_changed,
                     [&](int waiting, const QString& id, const QString& title, const QString& from) {
                       ++widget_sig_count;
                       last_sig_waiting = waiting;
                       last_sig_id = id;
                       last_sig_title = title;
                       last_sig_from = from;
                     });
    if (bus_screen) {
      QObject::connect(bus_screen, &rp::dashboard::bus::BusScreen::questions_waiting_changed,
                       [&](int, const QString&, const QString&, const QString&) {
                         ++screen_sig_count;
                       });
    }

    rp::dashboard::bus::QuestionsReport qr;
    qr.bus_path_name = "events.jsonl";
    qr.posts = 12;
    qr.all_count = 1;
    qr.waiting_count = 1;
    rp::dashboard::bus::Question q;
    q.id = "ev-q1";
    q.ts = "2026-12-14T10:00:00Z";
    q.from = "gemini-1";
    q.task = "T-0412";
    q.title = "ROADMAP section 13?";
    q.body = "Generate from log or drop?";
    q.options = {{"a", "Generate"}, {"b", "Drop"}};
    qr.questions = {q};

    std::string answered_id;
    std::string answered_opt;
    std::string answered_body;
    widget->set_answer_handler(
        [&](const std::string& id, const std::string& opt, const std::string& body) {
          answered_id = id;
          answered_opt = opt;
          answered_body = body;
        });
    widget->set_questions_report(qr);
    check(widget_sig_count == 1 && screen_sig_count == 1, "questions_waiting_changed emitted once");
    check(last_sig_waiting == 1 && last_sig_id == "ev-q1" &&
              last_sig_title == "ROADMAP section 13?" && last_sig_from == "gemini-1",
          "questions_waiting_changed payload");

    // Identical report does not re-emit
    widget->set_questions_report(qr);
    check(widget_sig_count == 1 && screen_sig_count == 1, "duplicate report deduplicated");

    check(widget->tabs()->tabText(1) == "Waiting on Cross (1)", "waiting count badge on tab");
    check(widget->questions_table()->rowCount() == 1, "1 question row");
    check(widget->option_buttons().size() == 2, "2 option buttons created");
    check(widget->questions_table()->item(0, 1)->background().color() == QColor("#7E57C2"),
          "question from gemini-1 gets the gemini fill");
    check(widget->question_body()->toPlainText().contains("Generate from log"), "question body");

    widget->reply_edit()->setText("Go with dashboard Board");
    widget->option_buttons().at(1)->click();
    check(answered_id == "ev-q1", "answer reply_to");
    check(answered_opt == "b", "answer option key");
    check(answered_body == "Go with dashboard Board", "answer note body");

    // Add a second newer waiting question and a peer-only question; test focus_questions_tab
    rp::dashboard::bus::Question q2;
    q2.id = "ev-q2";
    q2.ts = "2026-12-14T11:00:00Z";
    q2.from = "claude";
    q2.task = "T-0413";
    q2.title = "Approve theme tokens?";
    q2.body = "Obsidian default OK?";
    q2.addressed_to_overseer = true;
    rp::dashboard::bus::Question q_peer;
    q_peer.id = "ev-q-peer";
    q_peer.ts = "2026-12-14T12:00:00Z";
    q_peer.from = "codex";
    q_peer.to = {"claude"};
    q_peer.addressed_to_overseer = false;
    q_peer.title = "Peer check";
    q_peer.body = "Not for Cross";
    qr.all_count = 3;
    qr.waiting_count = 2;
    qr.questions = {q, q2, q_peer};
    widget->set_questions_report(qr);
    check(widget_sig_count == 2 && screen_sig_count == 2, "signal emitted on new question");
    check(last_sig_waiting == 2 && last_sig_id == "ev-q2" &&
              last_sig_title == "Approve theme tokens?" && last_sig_from == "claude",
          "newest waiting skips peer question");

    widget->tabs()->setCurrentIndex(0);
    if (bus_screen) {
      bus_screen->focus_questions_tab(QStringLiteral("ev-q2"));
      bus_screen->refresh_from_push();
    } else {
      widget->focus_questions_tab(QStringLiteral("ev-q2"));
      widget->refresh_from_push();
    }
    check(widget->tabs()->currentIndex() == 1, "focus_questions_tab switches to tab 1");
    check(widget->questions_table()->currentRow() == 1, "focus_questions_tab selects ev-q2");
    check(widget->question_body()->toPlainText().contains("Obsidian default OK?"),
          "focus_questions_tab renders selected question body");

    // Tab 3: Raw Feed + body preview
    rp::dashboard::bus::FeedReport feed;
    feed.bus_path_name = "events.jsonl";
    feed.posts = 12;
    feed.events = {
        {"ev-001", 1, "2026-12-09T17:21", "gemini-1", "RESULT", "T-0412", "review", "Phase 1 + 2",
         "Locked JSONL bus and control API ready.", true},
    };
    widget->set_feed_report(feed);
    check(widget->feed_table()->rowCount() == 1, "1 feed row");
    check(widget->feed_table()->item(0, 0)->background().color() == QColor("#7E57C2") &&
              widget->feed_table()->item(0, 0)->foreground().color() == QColor("#FFFFFF"),
          "feed row gemini fill, white text");
    check(widget->feed_body()->toPlainText().contains("Locked JSONL bus"), "feed body preview");
  }
  if (failures == 0) std::cout << "bus_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
