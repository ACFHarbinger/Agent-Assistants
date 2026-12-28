// Offscreen smoke test of the Agents screen group in the union shell: the Agents nav group
// and ca-home, the Server screen, the control-health banner against fake /health servers (the
// control server and a foreign service), themes, single-instance handoff, the command palette,
// and window/route persistence. The Rogue Play screens' own smoke test is dashboard_gui_smoke.
// Every server here is in-process on a port picked free.

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QSpinBox>
#include <QTabWidget>
#include <QCheckBox>
#include <QFontMetrics>
#include <QHostAddress>
#include <QLabel>
#include <QMenu>
#include <QSet>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTreeWidget>
#include <unistd.h>

#include <clocale>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

#include "support/isolated_settings.hpp"
#include "app/application_settings_dialog.hpp"
#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "screens/ca_settings/ca_settings_screen.hpp"
#include "app/single_instance.hpp"
#include "net/api_client.hpp"
#include "core/local_account.hpp"
#include "core/screen.h"
#include "core/settings_store.hpp"
#include "screens/agents/ca_home_screen.hpp"
#include "screens/server/server_screen.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool wait_for(QApplication& app, const std::function<bool()>& pred, int timeout_ms = 3000) {
  for (int waited = 0; waited < timeout_ms; waited += 10) {
    app.processEvents();
    if (pred()) return true;
    ::usleep(10000);
  }
  app.processEvents();
  return pred();
}

// A loopback port with nothing listening (bound once on port 0, then closed).
int closed_port() {
  QTcpServer probe;
  probe.listen(QHostAddress::LocalHost, 0);
  const int port = probe.serverPort();
  probe.close();
  return port;
}

// Answers health and selected read-only requests inside the Qt event loop.
class FakeHealthServer : public QObject {
 public:
  explicit FakeHealthServer(QByteArray body, QByteArray status = "200 OK")
      : body_(std::move(body)), status_(std::move(status)) {
    server_.listen(QHostAddress::LocalHost, 0);
    QObject::connect(&server_, &QTcpServer::newConnection, this, [this] {
      while (QTcpSocket* sock = server_.nextPendingConnection()) {
        QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock] {
          const auto route = sock->readAll().split(' ').value(1);
          auto reply = body_;
          if (route == "/worktrees")
            reply = R"({"worktrees":[{"id":"dev"},{"id":"art-lab"}],"read":["dev"],"write":"art-lab"})";
          if (route == "/workbench/runs/transitions?limit=25")
            reply = history;
          sock->write("HTTP/1.1 " + status_ + "\r\nContent-Type: application/json\r\nContent-Length: " +
                      QByteArray::number(reply.size()) + "\r\nConnection: close\r\n\r\n" + reply);
          sock->disconnectFromHost();
        });
        QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
      }
    });
  }
  QByteArray history = R"({"ok":true,"records":[
    {"at":1700000000,"kind":"transition","entity":"run1","from":"running","to":"done"},
    {"at":1700000001,"kind":"refused","entity":"run2","from":"failed","to":"queued"}]})";
  int port() const { return server_.serverPort(); }
  std::string url() const { return "http://127.0.0.1:" + std::to_string(port()); }

 private:
  QByteArray body_;
  QByteArray status_;
  QTcpServer server_;
};

QStringList nav_groups(const rp::dashboard::MainWindow& window) {
  QStringList out;
  for (int i = 0; i < window.nav_tree()->topLevelItemCount(); ++i) {
    out << window.nav_tree()->topLevelItem(i)->text(0);
  }
  return out;
}

void check_catalog_grants(QApplication& app, const std::filesystem::path& root,
                          const std::string& dead_url) {
  using namespace rp::dashboard;
  // A grant can expose the Unlock action, but never start a real catalog here.
  qputenv("RP_PROVENANCE_HOME", QByteArray::fromStdString((root / "empty-catalog").string()));
  for (const auto* key : {"RP_CATALOG_SESSION_ORIGIN", "RP_CATALOG_SESSION_TOKEN",
                          "RP_CATALOG_SESSION_MODE", "RP_CATALOG_SESSION_KEY_FILE"}) {
    qunsetenv(key);
  }
  LocalAccountStore first(root);
  check(first.create("demo", "").status == AccountStatus::kOk &&
            first.create("guest", "").status == AccountStatus::kOk, "create two isolated profiles");
  LocalAccountStore second(root);
  const auto demo = first.sign_in("demo", "");
  const auto guest = second.sign_in("guest", "");
  if (demo.status != AccountStatus::kOk || guest.status != AccountStatus::kOk) {
    check(false, "sign in both local profiles");
    return;
  }

  SettingsStore demo_settings(SettingsStore::default_path(root));
  SettingsStore guest_settings(SettingsStore::default_path(root));
  demo_settings.load();
  guest_settings.load();
  check(bind_account_settings(demo_settings, demo.account) &&
            bind_account_settings(guest_settings, guest.account), "bind separate local profiles");
  ApiClient demo_api(root), guest_api(root);
  demo_api.set_base_url(dead_url);
  guest_api.set_base_url(dead_url);
  demo_api.set_session({true, {}, "lead", {}, "overseer"});
  guest_api.set_session({true, {}, "lead", {}, "overseer"});
  const NavigationRequest preferences{"ca-settings", {{"tab", "dashboard"}}};
  MainWindow admin(&demo_api, &demo_settings, nullptr, root.string(), root.string(), preferences);
  MainWindow viewer(&guest_api, &guest_settings, nullptr, root.string(), root.string(), preferences);
  admin.set_local_operator(&first, demo.account);
  viewer.set_local_operator(&second, guest.account);
  admin.show();
  viewer.show();
  app.processEvents();

  auto grant = [&] { return admin.findChild<QCheckBox*>("catalogAccess_guest"); };
  auto no_grants = [](MainWindow& shell) {
    return !shell.findChild<QCheckBox*>("catalogAccess_guest") &&
           !shell.findChild<QCheckBox*>("catalogAccess_demo");
  };
  check(grant() && grant()->isVisible() && grant()->isEnabled() && !grant()->isChecked(),
        "first operator can grant References from Dashboard settings");
  check(no_grants(viewer), "guest cannot edit catalog permissions");
  check(viewer.navigate_to("private_catalog"), "guest navigates to References");
  auto* status = viewer.findChild<QLabel*>("catalogStatus");
  check(!viewer.findChild<QPushButton*>("catalogUnlock") && status && status->isVisible(),
        "guest starts closed with no Unlock action");

  // The two windows do not share an account store. Only the on-disk update
  // can change the still-open References screen in the guest window.
  if (grant() && status) {
    grant()->click();
    check(wait_for(app, [&] {
            return status->text().contains("key is not available");
          }), "grant reaches the open guest window with no key installed");
    // The settings pane may have rebuilt its checkboxes after the atomic write.
    if (grant() && grant()->isChecked()) grant()->click();
    else check(false, "guest grant persisted in the operator window");
    check(wait_for(app, [&] { return status->text().contains("disabled"); }),
          "revocation disables References without reopening it");
  }

  demo_api.set_session({true, {}, "partner1", {}, "partner"});
  admin.set_local_operator(&first, demo.account);
  check(no_grants(admin), "control partner cannot manage grants as the first local operator");
  check(admin.navigate_to("private_catalog"), "partner navigates to locked References");
  check(!admin.findChild<QPushButton*>("catalogUnlock") && !admin.findChild<QWidget*>("catalogSession"),
        "control partner cannot open the first operator's catalog");
  viewer.close();
  admin.close();
}

}  // namespace

// The Agents screens main_window.cpp registers: ca-home, the CA screens (S1 3, S2 6, S3 2, S4 1,
// S5 1) and the Server screen, which both groups share. A lane that registers a screen bumps this.
constexpr int kAgentsShellScreens = 15;

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const auto tmp_root = std::filesystem::temp_directory_path() /
                        ("ca_dashboard_gui_smoke_" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(tmp_root, ec);
  std::filesystem::create_directories(tmp_root, ec);

  const int dead_port = closed_port();
  const std::string dead_url = "http://127.0.0.1:" + std::to_string(dead_port);
  rp::dashboard::SettingsStore settings(rp::dashboard::SettingsStore::default_path(tmp_root));
  rp::dashboard::ApiClient api(tmp_root);
  api.set_base_url(dead_url);
  rp::dashboard::ServerLauncher launcher(tmp_root, "127.0.0.1", dead_port, tmp_root);
  rp::dashboard::MainWindow window(&api, &settings, &launcher, tmp_root.string(), tmp_root.string());

  // 1. Navigation: the Agents group beside Rogue Play's groups; Overview is the home screen.
  check(window.active_screen_id() == "overview", "first launch opens the Overview home screen");
  const QStringList groups = nav_groups(window);
  check(groups.contains("Agents") && groups.contains("Command & Telemetry") &&
            groups.contains("Art Review"),
        "both screen groups are in the nav");
  check(window.nav_item_text("ca-home") == "Agents Home", "nav lists Agents Home");
  check(window.nav_item_text("server") == "Server", "nav lists Server");
  for (const char* id : {"ca-home", "ca-chat", "ca-memory", "ca-graph", "ca-journal", "ca-topology",
                         "ca-overview", "ca-ops", "ca-tasks", "ca-board", "ca-schedule",
                         "ca-channels", "ca-terminals", "ca-settings", "ca-orchestrate",
                         "whiteboard", "server"}) {
    check(!window.nav_item_text(id).isEmpty(), id);
  }
  check(window.nav_item_text("overview") == "Overview" && window.nav_item_text("extract") == "Extract" &&
            window.nav_item_text("tasks") == "Tasks",
        "Rogue Play screens are listed beside the Agents screens");
  check(window.nav_item_text("ca-topology") == "Orion Topology", "nav lists Orion Topology");
  check(window.nav_item_text("ca-overview") == "Agent Overview", "scoped Agent Overview");
  check(window.nav_item_text("ca-tasks") == "Workflow Tasks", "scoped Workflow Tasks");
  QSet<QString> labels;
  for (int i = 0; i < window.nav_tree()->topLevelItemCount(); ++i) {
    auto* group = window.nav_tree()->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      const auto label = group->child(j)->text(0);
      check(!labels.contains(label), "unique navigation label");
      labels.insert(label);
    }
  }
  check(window.nav_item_text("ca-ops") == "Operations", "nav lists Operations");
  check(window.navigate_to("home") && window.active_screen_id() == "overview",
        "home alias opens Overview");
  check(window.navigate_to("agents") && window.active_screen_id() == "ca-home",
        "agents alias opens ca-home");
  window.set_nav_filter("uptime, live log");
  app.processEvents();
  check(window.visible_nav_item_count() == 1, "nav filter narrows to Server");
  window.set_nav_filter("");
  app.processEvents();

  // 2. ca-home: live Agents screens (no stale "still to come"), and unreachable control.
  auto* home = dynamic_cast<rp::dashboard::agents::CaHomeScreen*>(window.screen_by_id("ca-home"));
  check(home != nullptr && home->home_widget() != nullptr, "ca-home is a CaHomeScreen");
  if (home && home->home_widget()) {
    auto* hw = home->home_widget();
    check(hw->screens_tree()->topLevelItemCount() == 15, "ca-home lists all 15 live Agents screens");
    bool all_in_sidebar = true;
    for (int i = 0; i < hw->screens_tree()->topLevelItemCount(); ++i) {
      const std::string sid = hw->screens_tree()->topLevelItem(i)->text(1).toStdString();
      if (window.nav_item_text(sid).isEmpty()) all_in_sidebar = false;
    }
    check(all_in_sidebar, "every screen listed on ca-home exists in the sidebar");
    bool has_stale_still_to_come =
        home->descriptor().summary.find("still to come") != std::string::npos;
    for (QLabel* lbl : hw->findChildren<QLabel*>()) {
      if (lbl->text().contains(QStringLiteral("still to come"), Qt::CaseInsensitive)) {
        has_stale_still_to_come = true;
      }
    }
    check(!has_stale_still_to_come, "ca-home has no stale 'still to come' text");
    hw->refresh();
    check(wait_for(app, [&] { return hw->health_label()->text().contains("not reachable"); }),
          "ca-home reports CA control unreachable on a closed port");
  }

  // 2b. Phase 1 layout invariants:
  //     (a) Open Tasks tray defaults collapsed and never overlaps the header bar when expanded.
  //     (b) Header title & subtitle render in full without truncation at default window size.
  //     (c) Header reserves a clean account badge slot for MULTI-ACCOUNT (brief 7).
  {
    window.show();
    app.processEvents();

    auto* tray = window.task_tray();
    auto* hdr = window.header_bar();
    check(tray != nullptr && hdr != nullptr, "task tray and header bar exist");
    if (tray && hdr) {
      check(tray->is_collapsed(), "Open Tasks tray defaults to collapsed on fresh settings");
      check(!tray->panel_shown(), "collapsed Open Tasks tray hides its panel");

      // Populate an open task and expand: tray must sit strictly below the header bar.
      rp::dashboard::tasks::TaskList list;
      const std::string json = R"({"tasks":[
        {"id":"p1-1","title":"Check header non-overlap","status":"pending","where":"Header",
         "created_by":"gemini","description":"Verify tray clears header buttons and subtitle"}],
        "unread":1,"pending":1,"open":1})";
      check(rp::dashboard::tasks::parse_task_list_json(json, list), "phase 1 tray fixture parses");
      tray->set_task_list(list);
      tray->set_collapsed(false);
      app.processEvents();
      check(tray->panel_shown(), "expanded tray with open task is visible");
      check(!tray->geometry().intersects(hdr->geometry()),
            "expanded Open Tasks tray never overlaps the header bar");
      check(tray->geometry().top() > hdr->geometry().bottom(),
            "expanded Open Tasks tray sits strictly below the header bar");
      tray->set_collapsed(true);
      app.processEvents();
    }

    // Header title and subtitle must fit without truncation across representative Agents screens.
    auto* title_lbl = window.header_title_label();
    auto* summary_lbl = window.header_summary_label();
    check(title_lbl != nullptr && summary_lbl != nullptr, "header title and summary labels exist");
    if (title_lbl && summary_lbl) {
      for (const char* sid : {"ca-home", "ca-board", "ca-overview", "ca-settings"}) {
        check(window.navigate_to(sid), sid);
        app.processEvents();
        const QFontMetrics title_fm(title_lbl->font());
        const QFontMetrics sum_fm(summary_lbl->font());
        check(title_lbl->width() >= title_fm.horizontalAdvance(title_lbl->text()),
              "header title fits without horizontal truncation at default window size");
        const int needed_sum_w = sum_fm.horizontalAdvance(summary_lbl->text());
        const bool sum_fits_one_line = summary_lbl->width() >= needed_sum_w;
        const bool sum_wraps_cleanly =
            summary_lbl->wordWrap() &&
            summary_lbl->height() >= summary_lbl->heightForWidth(summary_lbl->width());
        check(sum_fits_one_line || sum_wraps_cleanly,
              "header subtitle fits in full (single line or clean wrap) at default window size");
        check(summary_lbl->width() >= 700,
              "header subtitle receives full content-pane width");
      }
    }

    // Header account badge slot starts hidden and cleanly mounts/replaces/clears a badge.
    check(window.header_account_slot() != nullptr && window.header_account_slot()->isHidden(),
          "header account badge slot starts hidden when empty");
    auto* fake_badge = new QLabel(QStringLiteral("Account: gemini-test"));
    window.set_header_account_badge(fake_badge);
    app.processEvents();
    check(!window.header_account_slot()->isHidden() &&
              fake_badge->parentWidget() == window.header_account_slot(),
          "set_header_account_badge mounts and shows badge in reserved header slot");
    if (tray && hdr) {
      tray->set_collapsed(false);
      app.processEvents();
      check(tray->geometry().top() > hdr->geometry().bottom(),
            "expanded tray still sits strictly below header when account badge is mounted");
      tray->set_collapsed(true);
    }
    window.set_header_account_badge(nullptr);
    app.processEvents();
    check(window.header_account_slot()->isHidden(),
          "clearing header account badge hides the slot again");
  }

  // 3. Server screen defaults: loopback, port 8878, auto-start off.
  check(window.navigate_to("server") && window.active_screen_id() == "server",
        "navigate to server");
  if (auto* srv = window.screen_by_id("server")) {
    auto* sw = qobject_cast<rp::dashboard::server::ServerWidget*>(srv->widget());
    check(sw != nullptr, "Server screen widget is a ServerWidget");
    if (sw) {
      check(sw->host_edit()->text() == "127.0.0.1", "Server form defaults to loopback");
      check(sw->port_spin()->value() == 8878, "Server form defaults to port 8878");
      check(!sw->autostart_check()->isChecked(), "Server auto-start defaults off");
    }
  }

  // 4. Health: closed port -> offline banner.
  window.check_control_health();
  check(wait_for(app, [&] { return window.is_offline_banner_visible(); }),
        "offline banner shown when control health fails");
  check(!window.is_control_online(), "control marked offline when port is closed");
  check(window.health_pill_text() == "Control: offline", "health pill reflects offline state");

  // 5. Health: CA control answers -> online, banner hidden, ca-home shows its fields.
  {
    FakeHealthServer ca(R"({"ok": true, "service": "ca-control", "version": "test"})");
    api.set_base_url(ca.url());
    window.check_control_health();
    check(wait_for(app, [&] { return window.is_control_online(); }), "ca-control /health is online");
    check(!window.is_offline_banner_visible(), "banner hidden once CA control answers");
    check(wait_for(app, [&] { return window.windowTitle().contains("Write art-lab"); }),
          "title shows server write target");
    check(window.windowTitle().contains(QString::fromStdString(tmp_root.filename().string())),
          "title keeps the launch checkout when the server writes elsewhere");
    auto* history = window.findChild<QMenu*>("workbenchTransitions");
    check(history, "run history menu");
    if (history) {
      QMetaObject::invokeMethod(history, "aboutToShow");
      check(wait_for(app, [&] { return history->actions().size() == 2; }), "two transitions loaded");
      if (history->actions().size() == 2) {
        check(history->actions().first()->text().contains("Refused") &&
              history->actions().last()->text().contains("running → done"), "run history newest first");
      }
      ca.history = R"({"ok":true,"records":[]})";
      QMetaObject::invokeMethod(history, "aboutToShow");
      check(wait_for(app, [&] {
          return !history->actions().isEmpty() && history->actions().first()->text().contains("No Workbench");
      }), "empty history replaces previous events");
    }
    check(window.health_pill_text() == "Control: online (ca-control)", "health pill names ca-control");
    if (home && home->home_widget()) {
      auto* hw = home->home_widget();
      hw->refresh();
      check(wait_for(app, [&] { return hw->health_label()->text() == "CA control is online"; }),
            "ca-home shows CA control online");
      check(hw->health_table()->rowCount() == 3, "ca-home lists the /health fields");
    }
  }

  // 6. Health: Rogue Play's control server answers -> port busy, never online.
  {
    FakeHealthServer rp_server(R"({"ok": true, "service": "rogue-play-dashboard"})");
    api.set_base_url(rp_server.url());
    window.check_control_health();
    check(wait_for(app, [&] {
            return window.banner_mode() == rp::dashboard::MainWindow::BannerMode::PortBusy;
          }),
          "Rogue Play's /health is reported as port busy");
    check(!window.is_control_online(), "Rogue Play's control server is never treated as online");
    check(!window.windowTitle().contains("art-lab"), "stale write target removed on disconnect");
    check(window.health_pill_text() == "Control: port busy", "health pill says port busy");
    check(window.offline_banner_text().contains("not CA control"), "banner says not CA control");
  }
  // CA control on a network bind that does not know the token: neither online nor another program.
  {
    FakeHealthServer locked(R"({"error": "authentication required"})", "401 Unauthorized");
    api.set_base_url(locked.url());
    window.check_control_health();
    check(wait_for(app, [&] { return window.health_pill_text() == "Control: sign-in required"; }),
          "health pill says that control asks for sign-in");
    check(!window.is_control_online() && !window.is_offline_banner_visible(),
          "no port-busy banner while control asks for sign-in");
    window.check_control_health();
    check(window.health_pill_text() == "Control: sign-in required", "the pill does not flicker at each check");
  }
  // Loopback /health after accounts exist: 200 with a null account is sign-in, not online.
  {
    FakeHealthServer unsigned_in(
        R"({"ok": true, "service": "ca-control", "session": {"accounts_initialized": true, "account": null}})");
    api.set_base_url(unsigned_in.url());
    window.check_control_health();
    check(wait_for(app, [&] { return window.health_pill_text() == "Control: sign-in required"; }),
          "a 200 health reply with a null account asks for sign-in");
    check(!window.is_control_online() && !window.is_offline_banner_visible(),
          "a null account is not treated as Control online");
  }
  api.set_base_url(dead_url);

  // 7. Theme and screen cycling.
  window.apply_theme("obsidian");
  check(settings.get_string("ui.theme") == "obsidian", "theme persisted in SettingsStore");
  check(window.styleSheet().contains("#090e1a"), "obsidian QSS applied from shared palette");
  {
    const std::string before = window.active_screen_id();
    window.cycle_screen(1);
    check(window.active_screen_id() != before, "cycle_screen(1) leaves the current screen");
    window.cycle_screen(-1);
    check(window.active_screen_id() == before, "cycle_screen(-1) returns to the previous screen");
  }

  // 8. Single instance: a second launch forwards --screen to this window.
  {
    check(rp::dashboard::SingleInstanceGuard::socket_name_for_data_root(tmp_root)
              .startsWith("ca-dashboard-"),
          "single-instance socket uses the CA prefix");
    window.navigate_to("ca-home");
    rp::dashboard::SingleInstanceGuard primary(tmp_root);
    check(primary.start_listening(), "SingleInstanceGuard listens cleanly");
    QString got_screen;
    QObject::connect(&primary, &rp::dashboard::SingleInstanceGuard::activation_requested,
                     &window, [&](const QString& v, const QString& s) {
                       got_screen = s;
                       window.activate_from_external(v, s);
                     });
    bool sent = false;
    std::thread sender([&]() {
      rp::dashboard::SingleInstanceGuard secondary(tmp_root);
      rp::dashboard::SingleInstancePayload p;
      p.screen_uri = "server";
      sent = secondary.try_send_to_existing(p, 1500);
    });
    for (int i = 0; i < 80 && got_screen.isEmpty(); ++i) {
      app.processEvents();
      ::usleep(10000);
    }
    sender.join();
    check(sent, "secondary SingleInstanceGuard sent payload and received OK ack");
    check(window.active_screen_id() == "server", "forwarded --screen switches to server");
  }

  // 9. Command palette: jumps to both screens, screen actions, global actions, plugins.
  {
    window.navigate_to("ca-home");
    app.processEvents();
    int jump_count = 0;
    bool has_home_refresh = false;
    for (const auto& e : window.collect_palette_entries()) {
      if (e.kind == rp::dashboard::PaletteKind::ScreenJump) ++jump_count;
      if (e.id == "ca-home.refresh") has_home_refresh = true;
    }
    check(jump_count >= kAgentsShellScreens + 25 - 1,
          "Ctrl+K palette jumps to the Agents screens and Rogue Play's screens");
    check(has_home_refresh, "Ctrl+K palette surfaces ca-home's refresh action");

    auto* pal = window.open_command_palette();
    check(pal != nullptr && window.active_command_palette() == pal,
          "open_command_palette shows live dialog");
    pal->set_query("go to server");
    app.processEvents();
    check(pal->result_count() >= 1 && pal->selected_entry_id() == "screen.server",
          "palette query 'go to server' selects screen.server");
    check(pal->execute_selected(), "palette executes selected jump");
    app.processEvents();
    check(window.active_screen_id() == "server", "palette jump switches to Server");

    auto* pal2 = window.open_command_palette();
    pal2->set_query("theme parchment");
    app.processEvents();
    check(pal2->execute_selected(), "palette executes Switch Theme: Parchment");
    app.processEvents();
    check(window.current_theme() == "parchment", "palette theme action switches to parchment");
    window.apply_theme("velvet");

    struct PluginScreen final : public rp::dashboard::Screen {
      QWidget* w = new QWidget();
      int ran_count = 0;
      rp::dashboard::ScreenDescriptor descriptor() const override {
        return {"plugin-smoke", "Plugin Smoke", "Agents", "Custom screen command check"};
      }
      QWidget* widget() override { return w; }
      std::vector<rp::dashboard::ScreenCommand> commands() override {
        return {{"plugin.custom_ping", "Run Custom Plugin Ping", "Plugin Smoke", "Ctrl+P",
                 "custom ping plugin", [this]() { ++ran_count; }}};
      }
      std::vector<rp::dashboard::ShortcutHint> shortcuts() const override {
        return {{"Ctrl+P", "Trigger custom plugin ping", "Plugin"}};
      }
    };
    auto plugin = std::make_unique<PluginScreen>();
    PluginScreen* plugin_ptr = plugin.get();
    window.register_screen(std::move(plugin));
    check(window.navigate_to("plugin-smoke"), "navigate to a later lane's screen");
    auto* pal3 = window.open_command_palette();
    pal3->set_query("custom plugin ping");
    app.processEvents();
    check(pal3->selected_entry_id() == "plugin.custom_ping",
          "custom screen action discovered without editing MainWindow");
    check(pal3->execute_selected(), "custom screen action executes cleanly");
    app.processEvents();
    check(plugin_ptr->ran_count == 1, "custom screen action callback fired once");

    auto* help = window.open_shortcut_help();
    check(help != nullptr && help->rendered_keys().contains("Ctrl+P") &&
              help->rendered_keys().contains("Ctrl+K"),
          "F1 overlay lists the screen's and the global shortcuts");
    help->close();
    app.processEvents();
  }

  // 10. Window geometry and last screen persist across a restart.
  window.navigate_to("server");
  window.resize(1420, 820);
  window.show();
  app.processEvents();
  const int saved_w = window.width();
  const int saved_h = window.height();
  window.close();
  app.processEvents();

  rp::dashboard::SettingsStore reloaded(rp::dashboard::SettingsStore::default_path(tmp_root));
  check(reloaded.load(), "reloaded settings after MainWindow close");
  check(reloaded.get_string("ui.last_screen") == "server", "last screen persisted on close");
  check(reloaded.get_int("window.width", 0) == saved_w &&
            reloaded.get_int("window.height", 0) == saved_h && saved_w >= 1420 && saved_h >= 820,
        "window geometry persisted on close");
  {
    rp::dashboard::MainWindow window2(&api, &reloaded, &launcher, tmp_root.string(),
                                      tmp_root.string());
    check(window2.active_screen_id() == "server", "second MainWindow restores ui.last_screen");
    check(window2.width() == saved_w && window2.height() == saved_h,
          "second MainWindow restores saved window geometry");

    auto* pal = window2.open_command_palette();
    pal->set_query("reset layout");
    app.processEvents();
    check(pal->result_count() >= 1 && pal->selected_entry_id() == "global.reset_layout",
          "palette finds global.reset_layout");
    check(pal->execute_selected(), "palette executes Reset Layout");
    app.processEvents();
  }
  {
    rp::dashboard::SettingsStore after_reset(rp::dashboard::SettingsStore::default_path(tmp_root));
    after_reset.load();
    rp::dashboard::MainWindow window3(&api, &after_reset, &launcher, tmp_root.string(),
                                      tmp_root.string());
    check(window3.active_screen_id() == "overview", "launch after Reset Layout starts on Overview");

    window3.push_notification({rp::dashboard::NotificationSeverity::Success, "run-1",
                               "Run finished", "smoke", "ca-home"});
    check(window3.notification_visible() && window3.notification_text() == "Run finished",
          "toast notification shows");
    window3.dismiss_notification();
    check(!window3.notification_visible(), "toast notification dismisses");
  }

  // Application Settings edits are scoped to one signed-in operator.
  {
    using namespace rp::dashboard;
    const auto root = tmp_root / "application-prefs";
    SettingsStore prefs(SettingsStore::default_path(root));
    prefs.load();
    LocalAccount first{"first", "First"};
    LocalAccount second{"second", "Second"};
    check(bind_account_settings(prefs, first), "bind first account");
    MainWindow shell(&api, &prefs, &launcher, root.string(), root.string());
    shell.show();
    auto open = [&] {
      app.sendPostedEvents(nullptr, QEvent::DeferredDelete);
      shell.findChild<QPushButton*>("headerSettings")->click();
      app.processEvents();
      return shell.findChild<QDialog*>("applicationSettings");
    };
    auto* dialog = open();
    check(dialog && dialog->isVisible(), "settings opens as a window");
    if (dialog) {
      auto* theme = dialog->findChild<QComboBox*>("ui.theme");
      auto* scale = dialog->findChild<QSpinBox*>("ui.font_scale");
      auto* panels = dialog->findChild<QCheckBox*>("ui.sidebar_collapsed");
      auto* tabs = dialog->findChild<QTabWidget*>();
      bool has_shortcuts = false;
      for (int i = 0; tabs && i < tabs->count(); ++i) has_shortcuts |= tabs->tabText(i) == "Shortcuts";
      check(has_shortcuts, "settings includes shortcuts");
      const auto capture = [&](QString name) {
        app.processEvents();
        const auto dir = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
        if (!dir.isEmpty()) check(dialog->grab().save(dir + "/" + name + ".png"), "settings shot");
      };
      capture("account");
      tabs->setCurrentIndex(ApplicationSettingsDialog::kAppearancePage);
      const auto old = theme->palette().color(QPalette::Base);
      theme->setCurrentIndex(theme->findData("parchment"));
      scale->setValue(115);
      panels->setChecked(true);
      check(prefs.value("ui.theme") != "parchment", "draft remains local");
      dialog->findChild<QPushButton*>("settingsUpdate")->click();
      capture("appearance");
      check(theme->palette().color(QPalette::Base) != old && shell.is_sidebar_collapsed(),
            "theme and panels apply live");
      SettingsStore disk(SettingsStore::default_path(root));
      disk.load();
      check(bind_account_settings(disk, first) && disk.value("ui.theme") == "parchment" &&
                disk.get_bool("ui.sidebar_collapsed", false), "stored for the first account");
      dialog->findChild<QPushButton*>("settingsDefaults")->click();
      check(scale->value() == 100, "defaults staged");
      dialog->findChild<QPushButton*>("settingsReload")->click();
      check(scale->value() == 115, "reload restores saved scale");
      scale->setValue(140);
      check(bind_account_settings(prefs, second) && !dialog->isVisible(), "switch closes drafts");
      dialog = open();
      check(dialog->findChild<QSpinBox*>("ui.font_scale")->value() == 100 &&
                !dialog->findChild<QCheckBox*>("ui.sidebar_collapsed")->isChecked(),
            "second account has independent defaults");
      dialog->reject();
    }
  }

  // 11. Dashboard preferences: unsaved edits hold the screen and the window; saved ones, and an
  // account switch, apply to the running window.
  {
    const auto prefs_root = tmp_root / "prefs";
    rp::dashboard::SettingsStore prefs(rp::dashboard::SettingsStore::default_path(prefs_root));
    prefs.load();
    rp::dashboard::MainWindow shell(&api, &prefs, &launcher, prefs_root.string(),
                                    prefs_root.string());
    shell.show();
    check(shell.navigate_to(rp::dashboard::NavigationRequest{"ca-settings", {{"tab", "dashboard"}}}),
          "open the Dashboard preferences");
    auto* screen = dynamic_cast<rp::dashboard::ca_settings::CaSettingsScreen*>(
        shell.screen_by_id("ca-settings"));
    check(screen != nullptr, "ca-settings screen");
    if (screen) {
      auto* tab = static_cast<rp::dashboard::ca_settings::DashboardTab*>(
          screen->settings_widget()->tab("dashboard"));
      auto answer = rp::dashboard::ca_settings::UnsavedChoice::kCancel;
      tab->set_unsaved_prompt([&answer] { return answer; });
      tab->theme_box()->setCurrentIndex(tab->theme_box()->findData("parchment"));
      check(!shell.navigate_to("server") && shell.active_screen_id() == "ca-settings",
            "Cancel keeps the screen");
      shell.navigate_back();
      check(shell.active_screen_id() == "ca-settings", "history navigation is held too");
      shell.close();
      app.processEvents();
      check(shell.isVisible(), "Cancel keeps the window open");

      tab->save_button()->click();
      check(shell.property("theme_id").toString() == "parchment", "a saved theme applies at once");
      tab->sidebar_check()->setChecked(true);
      tab->font_scale_spin()->setValue(120);
      tab->save_button()->click();
      check(shell.is_sidebar_collapsed() && std::fabs(shell.font_scale() - 1.2) < 1e-6,
            "saved sidebar and text size apply at once");

      prefs.set_account("lead");
      prefs.set_string("ui.theme", "obsidian");
      check(shell.property("theme_id").toString() == "obsidian", "a new value applies at once");
      prefs.set_account("local");
      check(shell.property("theme_id").toString() == "parchment",
            "switching account applies that account's theme");

      {
        // Reload applies what another instance wrote to this window.
        rp::dashboard::SettingsStore other(rp::dashboard::SettingsStore::default_path(prefs_root));
        other.load();
        other.set_string("ui.theme", "obsidian");
        other.save();
        tab->reload_button()->click();
        check(shell.property("theme_id").toString() == "obsidian",
              "Reload settings applies the other instance's theme");
        tab->theme_box()->setCurrentIndex(tab->theme_box()->findData("parchment"));
        tab->save_button()->click();
      }

      tab->theme_box()->setCurrentIndex(tab->theme_box()->findData("velvet"));
      answer = rp::dashboard::ca_settings::UnsavedChoice::kSave;
      check(shell.navigate_to("server") && shell.active_screen_id() == "server",
            "Save leaves the screen");
      check(prefs.value("ui.theme") == "velvet" &&
                shell.property("theme_id").toString() == "velvet",
            "and applies what it saved");

      // Cycling screens asks once, not once per screen, and a held switch reports nothing.
      shell.navigate_to("ca-settings");
      int asked = 0;
      tab->set_unsaved_prompt([&] {
        ++asked;
        return answer;
      });
      tab->theme_box()->setCurrentIndex(tab->theme_box()->findData("parchment"));
      answer = rp::dashboard::ca_settings::UnsavedChoice::kCancel;
      shell.cycle_screen(1);
      check(asked == 1 && shell.active_screen_id() == "ca-settings",
            "cycling with Cancel asks once and stays");
      shell.cycle_screen(-1);
      check(asked == 2 && shell.active_screen_id() == "ca-settings", "and backwards");
      QLabel* footer = nullptr;
      for (auto* label : shell.findChildren<QLabel*>()) {
        if (label->accessibleName() == "Status message") footer = label;
      }
      check(footer != nullptr, "footer label");
      if (footer) {
        footer->setText("unchanged");
        shell.activate_from_external("/media/clips/a.mp4", QString());
        check(shell.active_screen_id() == "ca-settings" && footer->text() == "unchanged",
              "a held video hand-off does not report success");
      }
      answer = rp::dashboard::ca_settings::UnsavedChoice::kDiscard;
      asked = 0;
      shell.cycle_screen(1);
      check(asked == 1 && shell.active_screen_id() != "ca-settings", "Discard cycles on");

      // Reset to default then Save leaves every key unset; applying it writes nothing back.
      shell.navigate_to("ca-settings");
      tab->theme_box()->setCurrentIndex(tab->theme_box()->findData("parchment"));
      tab->font_scale_spin()->setValue(120);
      tab->sidebar_check()->setChecked(true);
      check(tab->task_tray_check()->isChecked(), "the panel shows the collapsed startup default");
      tab->task_tray_check()->setChecked(false);
      tab->save_button()->click();
      check(!shell.task_tray()->is_collapsed(), "the saved expanded task tray state applies");
      tab->defaults_button()->click();
      tab->save_button()->click();
      check(shell.task_tray()->is_collapsed() && !shell.is_sidebar_collapsed() &&
                std::fabs(shell.font_scale() - 1.0) < 1e-6 &&
                shell.property("theme_id").toString() == "velvet",
            "the defaults apply to the window");
      for (const char* key :
           {"ui.theme", "ui.font_scale", "ui.sidebar_collapsed", "ui.task_tray_collapsed"}) {
        check(!prefs.contains(key), "a reset key stays unset");
      }
      prefs.set_account("partner1");
      check(!prefs.contains("ui.theme"), "an account switch writes no default");
      prefs.set_account("local");
    }
    shell.close();
    app.processEvents();
    check(!shell.isVisible(), "a clean window closes");
  }

  // 12. Opening the window on a fresh profile stores no theme or text size default.
  {
    const auto fresh_root = tmp_root / "fresh";
    rp::dashboard::SettingsStore fresh(rp::dashboard::SettingsStore::default_path(fresh_root));
    fresh.load();
    rp::dashboard::MainWindow shell(&api, &fresh, &launcher, fresh_root.string(),
                                    fresh_root.string());
    check(!fresh.contains("ui.theme") && !fresh.contains("ui.font_scale"),
          "startup writes no default");
  }

  // 13. Signed-in catalog grants and live changes made by a second instance.
  check_catalog_grants(app, tmp_root / "catalog-grants", dead_url);

  std::filesystem::remove_all(tmp_root, ec);
  if (g_failures == 0) {
    std::cout << "dashboard_gui_smoke: all checks passed\n";
    return 0;
  }
  std::cerr << "dashboard_gui_smoke: " << g_failures << " failure(s)\n";
  return 1;
}
