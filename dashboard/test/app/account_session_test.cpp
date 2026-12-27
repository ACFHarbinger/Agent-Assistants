// Drives sign-in, switch, log out and a rejected token through the real chooser, window and
// badge (app/account_session). Started by run_account_session_test.py, which serves a
// throwaway control server with test accounts and checks what reached it. Tokens come in
// through the environment and are never printed.

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTableWidget>
#include <QTimer>

#include <cstdlib>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>

#include "app/account_badge.hpp"
#include "app/account_session.hpp"
#include "app/login_dialog.hpp"
#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/account.hpp"
#include "support/isolated_settings.hpp"
#include "ui/frame/layout_store.hpp"

using namespace rp::dashboard;
using common::LayoutStore;

namespace {

struct Step {
  const char* what;
  std::function<bool()> run;  // true when done; called again until then
};

struct Context {
  QString url;
  std::filesystem::path data_root;
  std::string repo_root;
  std::unique_ptr<SettingsStore> settings;
  std::unique_ptr<TokenStore> tokens;
  std::deque<Step> steps;
  ApiClient* api = nullptr;  // the signed-in client of the current window
  ServerLauncher* launcher = nullptr;
  QElapsedTimer since_start;
  qint64 first_window_ms = -1;
  int windows = 0;
  int chooser_quits = 0;
  std::string local_profile;  // the machine profile that is signed in, as in a normal launch

  void add(const char* what, std::function<bool()> run) { steps.push_back({what, std::move(run)}); }
};

[[noreturn]] void fail(const std::string& why) {
  std::cerr << "FAIL: " << why << std::endl;
  std::_Exit(EXIT_FAILURE);
}

void require(bool ok, const std::string& what) {
  if (!ok) fail(what);
}

// What the review screen keeps for whoever is using it (meta::draft_key and positions).
const char* kDraft = "rp.dashboard.mediaMeta.lib::::art/one.png";
const char* kPosition = "review/positions/packs/dir";

QString work(const char* key) { return QSettings().value(QString::fromLatin1(key)).toString(); }

// A keyring that looks fine until asked, or refuses writes.
class BrokenTokenStore : public MemoryTokenStore {
 public:
  explicit BrokenTokenStore(bool only_writes) : only_writes_(only_writes) {}
  bool persistent() const override { return !broken_; }
  QString unavailable_reason() const override { return broken_ ? QStringLiteral("AA keyring stand-in refused.") : QString(); }
  void check() override { broken_ = !only_writes_; }
  void write(const QString& key, const QString& token) override {
    broken_ = true;
    MemoryTokenStore::write(key, token);
  }

 private:
  bool only_writes_;
  bool broken_ = false;
};

// Everything a person leaves in the settings while working, as `who` would.
const char* kWorkKeys[] = {"review/positions/packs/dir", "rp.dashboard.mediaMeta.lib::::art/one.png"};
const char* kLayoutKeys[] = {"atlas/saved_views/json", "ca_orchestrate/work_dir", "ca_orchestrate/roles",
                             "ca_orchestrate/mcp_config"};
const char* kStoreKeys[] = {"ui.last_screen", "extract.screen_session_v1", "extract.last_browse_dir",
                            "ca.board.workspace", "ca.terminals.workspace"};

QSettings search_settings() {
  return QSettings(QCoreApplication::organizationName(), QCoreApplication::applicationName() + "-search");
}

QString marked(const char* who, const char* key) {
  return QStringLiteral("AA-TEST-EVENT %1 %2").arg(who, key);
}

void leave_work(Context& c, const char* who) {
  QSettings general;
  for (const char* key : kWorkKeys) general.setValue(key, marked(who, key));
  QSettings search = search_settings();
  search.setValue("search.queryPresets", marked(who, "presets"));
  const auto layout = LayoutStore::make_settings();
  for (const char* key : kLayoutKeys) layout->setValue(key, marked(who, key));
  for (const char* key : kStoreKeys) c.settings->set_string(key, marked(who, key).toStdString());
  c.settings->save();
  const QString pane = QString::fromStdString((c.data_root / "dashboard" / "browser-pane").string());
  QDir().mkpath(pane);
  QFile cookie(pane + "/cookies");
  require(cookie.open(QIODevice::WriteOnly), "browser pane file written");
}

// Each of those keys holds `who`'s value, or, for an empty `who`, nothing that any account left.
void require_marked(const QString& value, const char* who, const char* key, const std::string& when) {
  const bool ok = who[0] ? value == marked(who, key) : !value.contains("AA-TEST-EVENT");
  require(ok, when + ": " + key + " holds '" + value.toStdString() + "'");
}

// What every data root of this OS user shares.
void require_user_work(const char* who, const std::string& when) {
  for (const char* key : kWorkKeys) require_marked(work(key), who, key, when);
  QSettings search = search_settings();
  require_marked(search.value("search.queryPresets").toString(), who, "presets", when);
}

// What belongs to the data root in use. The window has its own say about ui.last_screen, so
// only the account's mark is looked for.
void require_root_work(Context& c, const char* who, const std::string& when) {
  const auto layout = LayoutStore::make_settings();
  for (const char* key : kLayoutKeys) require_marked(layout->value(key).toString(), who, key, when);
  for (const char* key : kStoreKeys) {
    if (who[0] && std::string(key) == "ui.last_screen") continue;
    require_marked(QString::fromStdString(c.settings->get_string(key, "")), who, key, when);
  }
}

void require_work(Context& c, const char* who, const std::string& when) {
  require_user_work(who, when);
  require_root_work(c, who, when);
}

bool pane_exists(const Context& c) {
  return QDir(QString::fromStdString((c.data_root / "dashboard" / "browser-pane").string())).exists();
}

QString env(const char* name) {
  const QString value = qEnvironmentVariable(name);
  require(!value.isEmpty(), std::string("missing environment variable ") + name);
  return value;
}

LoginDialog* dialog() {
  for (QWidget* top : QApplication::topLevelWidgets()) {
    if (auto* login = qobject_cast<LoginDialog*>(top); login && login->isVisible()) return login;
  }
  return nullptr;
}

MainWindow* window() {
  for (QWidget* top : QApplication::topLevelWidgets()) {
    if (auto* main = qobject_cast<MainWindow*>(top); main && main->isVisible()) return main;
  }
  return nullptr;
}

// The chooser, once it can be typed into.
LoginDialog* chooser() {
  LoginDialog* login = dialog();
  if (!login || !login->findChild<QPushButton*>("loginSignIn")->isEnabled()) return nullptr;
  return login;
}

QString chooser_status() { return dialog()->findChild<QLabel*>("loginStatus")->text(); }

void submit(const QString& name, const QString& token) {
  LoginDialog* login = chooser();
  login->findChild<QComboBox*>("loginName")->setCurrentText(name);
  login->findChild<QLineEdit*>("loginToken")->setText(token);
  login->findChild<QPushButton*>("loginSignIn")->click();
}

QString badge_text() {
  auto* badge = window() ? window()->findChild<AccountBadge*>() : nullptr;
  return badge && badge->isVisible() ? badge->text() : QString();
}

void choose_menu(const char* action_name) {
  auto* badge = window()->findChild<AccountBadge*>();
  require(badge && badge->menu(), "the badge has a menu");
  for (QAction* action : badge->menu()->actions()) {
    if (action->objectName() == QLatin1String(action_name)) {
      action->trigger();
      return;
    }
  }
  fail(std::string("no menu action ") + action_name);
}

void screenshot(QWidget* widget, const char* name) {
  const QString dir = qEnvironmentVariable("AA_SHOTS_DIR");
  if (dir.isEmpty()) return;
  QDir().mkpath(dir);
  require(widget->grab().save(dir + "/" + name), "screenshot saved");
}

// A header screenshot, taken on a screen the throwaway host can fill.
void shoot_on_home(Context& c, const char* name) {
  c.add("open Agents Home", [] {
    require(window()->navigate_to("ca-home"), "home screen opens");
    return true;
  });
  auto ticks = std::make_shared<int>(0);
  c.add("screenshot", [ticks, name] {
    if (++*ticks < 15) return false;  // let the screen fill
    screenshot(window(), name);
    return true;
  });
}

QString saved_token(Context& c, const char* name) {
  const auto url = validate_control_url(c.url.toStdString()).url;
  return c.tokens->read(QString::fromStdString(account::token_key(c.data_root, url.host, url.port, name)));
}

// A request of the test's own, outside the dashboard's session: the runner's markers.
void send(Context& c, const QString& token, const QByteArray& verb, const QString& path, const QJsonObject& body,
          std::shared_ptr<int> status, QObject* owner) {
  AuthResolution auth;
  if (!token.isEmpty()) auth.authorization_header = "Bearer " + token.toStdString();
  auto* client = new ApiClient(ApiTarget{validate_control_url(c.url.toStdString()).url, auth}, owner);
  ApiRequest request;
  request.verb = verb;
  request.path = path;
  if (verb == "POST") {
    request.content_type = "application/json";
    request.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
  }
  client->send(request, client, [client, status](const ApiResponse& r) {
    *status = r.status;
    client->deleteLater();
  });
}

// One step that sends a request and waits for the wanted status.
void expect_request(Context& c, const char* what, const char* token_env, const QByteArray& verb, const QString& path,
                    const QJsonObject& body, int wanted) {
  auto status = std::make_shared<int>(-1);
  auto sent = std::make_shared<bool>(false);
  c.add(what, [&c, token_env, verb, path, body, wanted, status, sent, what] {
    if (!*sent) {
      *sent = true;
      send(c, token_env ? env(token_env) : QString(), verb, path, body, status, qApp);
      return false;
    }
    if (*status < 0) return false;
    require(*status == wanted, std::string(what) + ": HTTP " + std::to_string(*status));
    return true;
  });
}

void mark(Context& c, const char* name) {
  expect_request(c, name, nullptr, "GET", QStringLiteral("/health?mark=%1").arg(name), {}, 200);
}

void sign_in_as(Context& c, const QString& name, const char* token_env, const QString& badge) {
  c.add("choose an account", [name, token_env] {
    if (!chooser()) return false;
    submit(name, token_env ? env(token_env) : QString());
    return true;
  });
  c.add("signed in", [badge] {
    if (dialog() || !window()) return false;
    require(badge_text() == badge, "badge is '" + badge_text().toStdString() + "', not '" + badge.toStdString() + "'");
    return true;
  });
}

void quit_from_chooser(Context& c) {
  c.add("quit from the chooser", [&c] {
    if (!dialog()) return false;
    ++c.chooser_quits;
    dialog()->findChild<QPushButton*>("loginQuit")->click();
    return true;
  });
}

void full_script(Context& c) {
  c.add("chooser before any window", [] {
    if (!chooser()) return false;
    require(!window(), "no window before sign-in");
    require(dialog()->findChild<QLineEdit*>("loginToken")->echoMode() == QLineEdit::Password, "token is masked");
    screenshot(dialog(), "chooser.png");
    submit("lead", "AA-TEST-EVENT-wrong-token");
    return true;
  });
  c.add("a bad token is refused", [] {
    if (!chooser() || !chooser_status().contains("Not accepted")) return false;
    require(!window(), "a bad token opens nothing");
    require(dialog()->findChild<QLineEdit*>("loginToken")->text().isEmpty(), "bad token cleared");
    screenshot(dialog(), "chooser-rejected.png");
    return true;
  });
  // The picked name is partner1; the token is lead's. The server's answer wins.
  sign_in_as(c, "partner1", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("lead is remembered", [&c] {
    require(c.settings->get_string("auth.last_account", "") == "lead", "last account is the server's name");
    require(c.settings->get_string("auth.profiles", "") == "lead", "profiles hold names only");
    require(saved_token(c, "lead") == env("AA_LEAD_TOKEN"), "token saved under the server's name");
    return true;
  });
  shoot_on_home(c, "badge-overseer.png");
  c.add("open the bus screen", [] {
    require(window()->navigate_to("bus"), "bus screen opens");
    return true;
  });
  c.add("answer a question from the bus screen", [] {
    for (auto* table : window()->findChildren<QTableWidget*>()) {
      if (table->columnCount() != 5 || table->rowCount() == 0 || table->horizontalHeaderItem(4)->text() != "State") {
        continue;
      }
      table->setCurrentCell(0, 0);
      for (auto* edit : window()->findChildren<QLineEdit*>()) {
        if (edit->placeholderText().startsWith("Optional note")) edit->setText("AA-TEST-EVENT note");
      }
      for (auto* button : window()->findChildren<QPushButton*>()) {
        if (button->text().startsWith("(a)")) {
          button->click();
          return true;
        }
      }
    }
    return false;
  });
  c.add("the answer is recorded", [] {
    for (auto* label : window()->findChildren<QLabel*>()) {
      if (label->text() == "Answer recorded on bus.") return true;
    }
    return false;
  });
  auto posted = std::make_shared<int>(-1);
  c.add("post a task", [&c, posted] {
    c.api->post_json("/bus/task", QJsonObject{{"title", "AA-TEST-EVENT task from lead"}},
                     [posted](const ApiResponse& r) { *posted = r.status; });
    return true;
  });
  c.add("the task is posted", [posted] {
    if (*posted < 0) return false;
    require(*posted == 201, "lead may post a task");
    return true;
  });

  // Switch: nothing of lead's may remain.
  auto old_window = std::make_shared<QPointer<MainWindow>>();
  const QString pane = QString::fromStdString((c.data_root / "dashboard" / "browser-pane").string());
  mark(c, "before-switch");
  c.add("lead's preferences are lead's own", [&c] {
    require(c.settings->account() == "lead", "preferences follow the server's name, not " + c.settings->account());
    c.settings->set_string("ui.theme", "parchment");
    c.settings->set_string("ui.font_scale", "1.25");
    c.settings->set_string("ca.board.workspace", "AA-TEST-EVENT lead's workspace");
    // How lead keeps the sidebar: hidden, on the Agent Desk.
    c.settings->set_string("ui.nav_desk", "crew");
    c.settings->set_string("ui.sidebar_collapsed", "true");
    c.settings->save();
    QApplication::processEvents();
    require(window()->is_sidebar_collapsed() && window()->nav_desk() == "crew", "lead's window follows both");
    return true;
  });
  c.add("switch account", [old_window, pane] {
    QDir().mkpath(pane);
    QFile cookie(pane + "/cookies");
    require(cookie.open(QIODevice::WriteOnly), "browser pane file written");
    LayoutStore::save_filter_string("bus", "query", "AA-TEST-EVENT lead's filter");
    QSettings settings;
    settings.setValue(QString::fromLatin1(kDraft), "AA-TEST-EVENT lead's unsaved note");
    settings.setValue(QString::fromLatin1(kPosition), "art/lead");
    settings.sync();
    *old_window = window();
    choose_menu("accountSwitch");
    return true;
  });
  c.add("the old window is gone", [&c, old_window, pane] {
    if (!chooser()) return false;
    require(old_window->isNull() && !window(), "old window destroyed");
    require(!QDir(pane).exists(), "browser pane storage removed");
    require(LayoutStore::load_filter_string("bus", "query").isEmpty(), "filters cleared");
    require(!LayoutStore::load_last_route().has_value(), "remembered screen cleared");
    require(work(kDraft).isEmpty() && work(kPosition).isEmpty(), "lead's draft and position are out of sight");
    require(saved_token(c, "lead") == env("AA_LEAD_TOKEN"), "switching keeps lead's saved token");
    require(dialog()->findChild<QComboBox*>("loginName")->findText("lead") >= 0, "lead is offered");
    return true;
  });
  mark(c, "after-switch");
  sign_in_as(c, "partner1", "AA_PARTNER_TOKEN", "partner1 · partner");
  c.add("nothing of lead's preferences reaches the partner", [&c] {
    require(c.settings->account() == "partner1", "preferences follow the partner");
    require(c.settings->get_string("ui.theme", "velvet") != "parchment", "lead's theme stayed behind");
    require(c.settings->get_string("ui.font_scale", "1") != "1.25", "lead's text size stayed behind");
    require(c.settings->get_string("ca.board.workspace", "").empty(), "lead's workspace stayed behind");
    require(!c.settings->get_bool("ui.sidebar_collapsed", false) && !window()->is_sidebar_collapsed(),
            "lead's hidden sidebar stayed behind: the partner's is shown");
    require(c.settings->get_string("ui.nav_desk", "all") == "all" && window()->nav_desk() == "all",
            "lead's desk stayed behind: the partner sees every screen");
    c.settings->set_string("ui.theme", "obsidian");
    c.settings->save();
    return true;
  });
  c.add("the partner badge says what it cannot do", [] {
    auto* badge = window()->findChild<AccountBadge*>();
    require(badge->toolTip().contains("need an overseer"), "partner tooltip");
    return true;
  });
  shoot_on_home(c, "badge-partner.png");
  c.add("open the bus screen as the partner", [] {
    require(window()->navigate_to("bus"), "bus screen opens");
    return true;
  });
  c.add("the bus screen says it too", [] {
    for (auto* label : window()->findChildren<QLabel*>()) {
      if (label->text().contains("partner accounts cannot use this") && label->isVisible()) {
        screenshot(window(), "bus-partner.png");
        return true;
      }
    }
    return false;
  });
  c.add("no advice to start a server that answered", [] {
    for (auto* label : window()->findChildren<QLabel*>()) {
      require(!label->isVisible() || !label->text().contains("just app control"), "no start-server hint for a 403");
    }
    for (auto* button : window()->findChildren<QPushButton*>()) {
      require(!button->isVisible() || !button->text().startsWith("Bus:"), "no bus count for a partner");
    }
    return true;
  });
  auto board = std::make_shared<QString>();
  c.add("partner reads the board", [&c, board] {
    c.api->get_json("/board/project", [board](const ApiResponse& r) { *board = r.error; });
    return true;
  });
  c.add("and is told why not", [board] {
    if (board->isEmpty()) return false;
    require(board->startsWith("partner accounts cannot use this"), board->toStdString());
    return true;
  });
  auto refused = std::make_shared<QString>();
  c.add("partner tries to post", [&c, refused] {
    c.api->post_json("/bus/task", QJsonObject{{"title", "AA-TEST-EVENT task from partner"}},
                     [refused](const ApiResponse& r) { *refused = QString::number(r.status) + " " + r.error; });
    return true;
  });
  c.add("and is told why not", [refused] {
    if (refused->isEmpty()) return false;
    require(refused->startsWith("403 partner accounts cannot use this"), refused->toStdString());
    require(!dialog() && window(), "a 403 does not end the session");
    return true;
  });
  mark(c, "end-partner");
  c.add("switch back", [] {
    choose_menu("accountSwitch");
    return true;
  });
  sign_in_as(c, "lead", nullptr, "lead · overseer");  // blank: the saved token
  c.add("lead's preferences are back", [&c] {
    require(c.settings->account() == "lead", "preferences follow lead");
    require(c.settings->get_string("ui.theme", "") == "parchment", "lead's theme");
    require(c.settings->get_string("ca.board.workspace", "") == "AA-TEST-EVENT lead's workspace", "lead's workspace");
    require(c.settings->get_bool("ui.sidebar_collapsed", false) && window()->is_sidebar_collapsed(),
            "lead's sidebar is hidden again");
    require(c.settings->get_string("ui.nav_desk", "all") == "crew" && window()->nav_desk() == "crew",
            "lead's desk is open again");
    return true;
  });
  c.add("lead's unsaved work is back", [] {
    require(work(kDraft) == "AA-TEST-EVENT lead's unsaved note" && work(kPosition) == "art/lead",
            "draft and position restored");
    return true;
  });

  c.add("log out", [] {
    choose_menu("accountLogout");
    return true;
  });
  c.add("logging out forgets the token", [&c] {
    if (!chooser()) return false;
    require(!window(), "window gone after log out");
    require(saved_token(c, "lead").isEmpty(), "lead's saved token removed");
    require(saved_token(c, "partner1") == env("AA_PARTNER_TOKEN"), "partner1's is not");
    require(c.settings->get_string("auth.last_account", "x").empty(), "no last account");
    submit("lead", {});
    return true;
  });
  c.add("lead needs the token again", [] {
    if (!chooser() || !chooser_status().contains("No saved token for lead")) return false;
    return true;
  });
  sign_in_as(c, "partner1", nullptr, "partner1 · partner");

  // Disabled while signed in.
  expect_request(c, "an overseer disables partner1", "AA_LEAD_TOKEN", "POST", "/accounts",
                 {{"name", "partner1"}, {"role", "partner"}, {"enabled", false}}, 200);
  c.add("the session ends", [&c] {
    if (!chooser()) return false;
    require(!window(), "window gone after rejection");
    require(chooser_status().contains("session ended"), chooser_status().toStdString());
    require(saved_token(c, "partner1").isEmpty(), "rejected token removed");
    screenshot(dialog(), "chooser-session-ended.png");
    submit("partner1", env("AA_PARTNER_TOKEN"));
    return true;
  });
  c.add("a disabled account cannot sign in", [] {
    if (!chooser() || !chooser_status().contains("Not accepted")) return false;
    require(!window(), "disabled account opens nothing");
    return true;
  });
  sign_in_as(c, "lead2", "AA_LEAD2_TOKEN", "lead2 · overseer");
  expect_request(c, "lead2's token is rotated", "AA_LEAD_TOKEN", "POST", "/accounts",
                 {{"name", "lead2"}, {"role", "overseer"}}, 200);
  c.add("a rotated token ends the session", [] {
    if (!chooser()) return false;
    require(!window() && chooser_status().contains("session ended"), "rotated token");
    return true;
  });
  quit_from_chooser(c);
}

// CA_DASHBOARD_TOKEN signs in without asking, and switching still asks.
void override_script(Context& c) {
  c.add("signed in by the override", [&c] {
    if (!window()) return false;
    require(c.chooser_quits == 0 && badge_text() == "lead · overseer", "server's name for the override");
    require(c.settings->get_string("auth.last_account", "").empty(), "an override is not remembered");
    require(saved_token(c, "lead").isEmpty(), "an override is not saved");
    return true;
  });
  c.add("switch account", [] {
    choose_menu("accountSwitch");
    return true;
  });
  c.add("the override does not sign back in", [] { return chooser() && !window(); });
  quit_from_chooser(c);
}

// The program as it is launched: a machine profile owns the preferences, and the accounts of
// the control server share them. What each of them had open in the sidebar is still its own.
void profile_script(Context& c) {
  sign_in_as(c, "lead", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("lead hides the sidebar on Agent Desk", [&c] {
    require(c.settings->account() == "operator", "the profile's preferences, not " + c.settings->account());
    window()->set_nav_desk("crew");
    window()->set_sidebar_collapsed(true);
    choose_menu("accountSwitch");
    return true;
  });
  sign_in_as(c, "partner1", "AA_PARTNER_TOKEN", "partner1 · partner");
  c.add("the partner starts on All Screens with the sidebar shown", [&c] {
    require(c.settings->account() == "operator", "still the profile's preferences");
    require(window()->nav_desk() == "all", "lead's desk stayed behind, not " + window()->nav_desk());
    require(!window()->is_sidebar_collapsed(), "lead's hidden sidebar stayed behind");
    window()->set_nav_desk("review");
    choose_menu("accountSwitch");
    return true;
  });
  sign_in_as(c, "lead", nullptr, "lead · overseer");  // blank: the saved token
  c.add("lead's desk and hidden sidebar are back", [] {
    require(window()->nav_desk() == "crew", "lead's desk, not " + window()->nav_desk());
    require(window()->is_sidebar_collapsed(), "lead's sidebar is hidden again");
    choose_menu("accountSwitch");
    return true;
  });
  sign_in_as(c, "partner1", nullptr, "partner1 · partner");
  c.add("the partner's desk is back too", [] {
    require(window()->nav_desk() == "review", "the partner's desk, not " + window()->nav_desk());
    require(!window()->is_sidebar_collapsed(), "the partner's sidebar is shown");
    window()->close();
    return true;
  });
}

// The next start of the program: the saved token signs in, a refused one is dropped.
void saved_script(Context& c) {
  c.add("the saved token signs in", [] {
    if (!window()) return false;
    require(!dialog() && badge_text() == "lead · overseer", "saved token used");
    window()->close();
    return true;
  });
}

void stale_script(Context& c) {
  c.add("a refused saved token brings the chooser", [&c] {
    if (!chooser()) return false;
    require(!window(), "no window");
    require(chooser_status().contains("saved token for lead was not accepted"), chooser_status().toStdString());
    require(saved_token(c, "lead").isEmpty(), "refused token removed");
    return true;
  });
  quit_from_chooser(c);
}

// No accounts: as before, no chooser and no badge.
void open_script(Context& c) {
  auto posted = std::make_shared<int>(-1);
  c.add("straight to the window", [&c, posted] {
    if (!window()) return false;
    require(!dialog(), "no chooser");
    auto* badge = window()->findChild<AccountBadge*>();
    require(badge && !badge->isVisible(), "no badge");
    require(c.api->auth().authorization_header.empty(), "no token sent");
    require(account::identity_key(c.api->auth()) == "local", "identity is local");
    screenshot(window(), "no-accounts.png");
    c.api->post_json("/bus/task", QJsonObject{{"title", "AA-TEST-EVENT task without accounts"}},
                     [posted](const ApiResponse& r) { *posted = r.status; });
    return true;
  });
  c.add("posted", [posted] {
    if (*posted < 0) return false;
    require(*posted == 201, "local overseer may post");
    window()->close();
    return true;
  });
}

void unreachable_script(Context& c) {
  c.add("the chooser says the server cannot be reached", [] {
    if (!dialog() || !chooser_status().contains("cannot be reached")) return false;
    require(!window(), "no window");
    require(!dialog()->findChild<QPushButton*>("loginSignIn")->isEnabled(), "cannot sign in");
    require(dialog()->findChild<QPushButton*>("loginRetry")->isVisible(), "retry is offered");
    require(!dialog()->findChild<QPushButton*>("loginStartServer"), "no start button unless wired");
    screenshot(dialog(), "chooser-unreachable.png");
    return true;
  });
  quit_from_chooser(c);
}

// A run that ends without a switch or log out, then CA_DASHBOARD_TOKEN for another account.
void lead_leaves_work_script(Context& c) {
  sign_in_as(c, "lead", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("lead works, then closes the window", [&c] {
    leave_work(c, "lead");
    window()->close();
    return true;
  });
}

void handover_script(Context& c) {
  c.add("the override signs in as partner1", [&c] {
    if (!window()) return false;
    require(badge_text() == "partner1 · partner", "partner1 by override");
    require_work(c, "", "under another account's override");
    require(!pane_exists(c), "lead's browser pane storage removed");
    require(c.settings->get_string("auth.last_account", "") == "lead", "an override is not remembered");
    leave_work(c, "partner1");
    choose_menu("accountLogout");
    return true;
  });
  sign_in_as(c, "lead", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("lead has lead's work", [&c] {
    require_work(c, "lead", "lead signs in again");
    choose_menu("accountSwitch");
    return true;
  });
  sign_in_as(c, "partner1", "AA_PARTNER_TOKEN", "partner1 · partner");
  c.add("partner1 has partner1's", [&c] {
    require_work(c, "partner1", "partner1 signs in again");
    window()->close();
    return true;
  });
}

// No accounts, then lead is created while the dashboard is open.
void bootstrap_script(Context& c) {
  auto token = std::make_shared<QString>();
  c.add("a window without accounts", [&c, token] {
    if (!window()) return false;
    require(badge_text().isEmpty(), "no badge yet");
    leave_work(c, "local");
    c.api->post_json("/accounts", QJsonObject{{"name", "lead"}, {"role", "overseer"}},
                     [token](const ApiResponse& r) { *token = r.json.object().value("token").toString(); });
    return true;
  });
  c.add("lead exists", [token] {
    if (token->isEmpty()) return false;
    window()->check_control_health();
    return true;
  });
  c.add("the chooser takes over and the work stays", [&c, token] {
    if (!chooser()) return false;
    require(!window(), "window gone");
    require_work(c, "local", "accounts appeared");
    require(pane_exists(c), "nothing was cleared");
    submit("lead", *token);
    return true;
  });
  c.add("the first account has the work", [&c] {
    if (dialog() || !window()) return false;
    require(badge_text() == "lead · overseer", "lead signed in");
    require_work(c, "local", "first sign-in");
    return true;
  });
  // A second account starts with no one's work, in its own preference file or elsewhere.
  auto second = std::make_shared<QString>();
  c.add("a second account is made", [&c, second] {
    c.api->post_json("/accounts", QJsonObject{{"name", "lead2"}, {"role", "overseer"}},
                     [second](const ApiResponse& r) { *second = r.json.object().value("token").toString(); });
    return true;
  });
  c.add("switch to it", [second] {
    if (second->isEmpty()) return false;
    choose_menu("accountSwitch");
    return true;
  });
  c.add("choose the second account", [second] {
    if (!chooser()) return false;
    submit("lead2", *second);
    return true;
  });
  c.add("it has none of the work", [&c] {
    if (dialog() || !window()) return false;
    require(c.settings->account() == "lead2", "preferences follow lead2");
    require_work(c, "", "a second account");
    window()->close();
    return true;
  });
}

// Accounts live on the server only: no accounts.json under this data root.
void remote_script(Context& c) {
  c.add("the window shows first, then the chooser", [&c] {
    if (!chooser()) return false;
    require(!window(), "window gone");
    require(c.windows == 1, "one window, no loop");
    submit("lead", env("AA_LEAD_TOKEN"));
    return true;
  });
  c.add("signed in", [&c] {
    if (dialog() || !window()) return false;
    require(badge_text() == "lead · overseer" && c.windows == 2, "lead, in a second window");
    window()->close();
    return true;
  });
}

// The server is not up yet when the dashboard starts with CA_DASHBOARD_TOKEN.
void late_script(Context& c) {
  c.add("the chooser waits for the server", [&c] {
    if (!dialog() || !chooser_status().contains("cannot be reached")) return false;
    require(!window(), "no window");
    QFile flag(env("AA_SERVE_FLAG"));
    require(flag.open(QIODevice::WriteOnly), "server asked for");
    return true;
  });
  c.add("the override signs in once it answers", [&c] {
    if (!window()) return false;
    require(!dialog() && badge_text() == "lead · overseer", "no typing needed");
    window()->close();
    return true;
  });
}

// A server that accepts and never replies must not hold the window back without accounts.
void hang_script(Context& c) {
  c.add("the window is up at once", [&c] {
    if (!window()) return false;
    require(!dialog(), "no chooser");
    require(c.first_window_ms >= 0 && c.first_window_ms < 1500,
            "first window after " + std::to_string(c.first_window_ms) + " ms");
    std::cout << "first window without accounts, server silent: " << c.first_window_ms << " ms\n";
    window()->close();
    return true;
  });
}

// A server the dashboard started outlives a switch and a rejected token.
void owned_script(Context& c) {
  const auto still_up = [&c](const char* when) {
    require(c.launcher->state() == ServerLauncher::State::kRunningOwned, std::string("owned server ") + when);
  };
  sign_in_as(c, "lead", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("switch", [] {
    choose_menu("accountSwitch");
    return true;
  });
  c.add("the server is still there", [still_up] {
    if (!chooser()) return false;
    still_up("after a switch");
    return true;
  });
  sign_in_as(c, "lead2", "AA_LEAD2_TOKEN", "lead2 · overseer");
  expect_request(c, "lead2's token is rotated", "AA_LEAD_TOKEN", "POST", "/accounts",
                 {{"name", "lead2"}, {"role", "overseer"}}, 200);
  c.add("the server survives a rejected token", [still_up] {
    if (!chooser()) return false;
    still_up("after a rejected token");
    return true;
  });
  sign_in_as(c, "lead", nullptr, "lead · overseer");
  c.add("closing the program's window stops it", [&c] {
    window()->close();
    require(c.launcher->state() == ServerLauncher::State::kStopped, "owned server stopped on exit");
    return true;
  });
}

// The Server screen points the client at another server mid-session.
void moved_script(Context& c) {
  sign_in_as(c, "lead", "AA_LEAD_TOKEN", "lead · overseer");
  c.add("a failed keyring write is said", [] {
    require(window()->statusBar()->currentMessage().contains("kept only until"),
            "status bar: " + window()->statusBar()->currentMessage().toStdString());
    return true;
  });
  c.add("move to another server", [&c] {
    leave_work(c, "lead");
    require(c.api->set_base_url(env("AA_OTHER_URL").toStdString()), "address accepted");
    require(c.api->auth().authorization_header.empty(), "the token is dropped before anything is sent");
    return true;
  });
  c.add("the chooser asks about the new server", [&c] {
    if (!dialog() || !chooser_status().contains("Something else answers")) return false;
    require(!window(), "window gone");
    require(chooser_status().contains(env("AA_OTHER_URL")), "names the new address");
    require_work(c, "", "after the move");
    require(saved_token(c, "lead") == env("AA_LEAD_TOKEN"), "the first server's saved token is kept");
    return true;
  });
  quit_from_chooser(c);
}

// The chooser must not promise a keyring that does not work.
void broken_keyring_script(Context& c) {
  c.add("the chooser says the token will not be kept", [] {
    if (!dialog()) return false;
    const QString note = dialog()->findChild<QLabel*>("loginStorageNote")->text();
    require(note.startsWith("AA keyring stand-in refused.") && note.contains("only until"), note.toStdString());
    return true;
  });
  quit_from_chooser(c);
}

// CA_DASHBOARD_TOKEN with no sign of accounts and no server: as without it.
void override_down_script(Context& c) {
  c.add("the window is up at once, with no chooser", [&c] {
    if (!window() && !dialog()) return false;
    require(!dialog() && window(), "no chooser");
    require(badge_text().isEmpty() && c.api->auth().authorization_header.empty(), "nobody is signed in");
    require(c.first_window_ms >= 0 && c.first_window_ms < 1500,
            "first window after " + std::to_string(c.first_window_ms) + " ms");
    window()->close();
    return true;
  });
}

// CA_DASHBOARD_TOKEN and accounts only a running server knows of: signed in before any window.
void override_remote_script(Context& c) {
  c.add("the override signs in without the chooser", [&c] {
    require(!dialog(), "no chooser");
    if (!window() || badge_text().isEmpty()) return false;
    require(badge_text() == "lead · overseer" && c.windows == 1, "lead, in the first window");
    window()->close();
    return true;
  });
}

// Runs one start of the program through run_account_app; every step must have run.
void run_once(Context& c, const std::function<void(Context&)>& script) {
  script(c);
  QTimer timer;
  QDeadlineTimer deadline(40000);
  bool busy = false;
  QObject::connect(&timer, &QTimer::timeout, qApp, [&] {
    if (busy || c.steps.empty()) return;
    busy = true;
    if (c.steps.front().run()) {
      c.steps.pop_front();
      deadline.setRemainingTime(40000);
    } else if (deadline.hasExpired()) {
      fail(std::string("timed out at: ") + c.steps.front().what);
    }
    busy = false;
  });
  timer.start(100);

  AccountApp app;
  app.data_root = c.data_root;
  app.control_url = c.url.toStdString();
  app.local_profile = c.local_profile;
  app.make_window = [&c](ApiClient& api) -> std::unique_ptr<QMainWindow> {
    c.api = &api;
    ++c.windows;
    if (c.first_window_ms < 0) c.first_window_ms = c.since_start.elapsed();
    auto main = std::make_unique<MainWindow>(&api, c.settings.get(), c.launcher, c.data_root.string(), c.repo_root,
                                             std::nullopt, (c.data_root / "screens").string());
    main->resize(1280, 800);
    main->show();
    QTimer::singleShot(0, main.get(), &MainWindow::check_control_health);
    return main;
  };
  c.since_start.start();
  c.first_window_ms = -1;
  const int code = run_account_app(app, *c.settings, *c.tokens);
  require(code == 0, "exit code " + std::to_string(code));
  require(c.steps.empty(), std::string("ended early, before: ") + (c.steps.empty() ? "" : c.steps.front().what));
}

// The program is pointed at another data root, as the same OS user.
void use_root(Context& c, const std::filesystem::path& root) {
  c.data_root = root;
  c.settings = std::make_unique<SettingsStore>(SettingsStore::default_path(root));
  c.settings->load();
  LayoutStore::set_backing_file(LayoutStore::backing_file_for_data_root(root.string()));
}

// Two data roots, A and B, under one OS user. What each root holds stays with whoever made it
// there; what the roots share follows the account that signed in last.
void two_roots(Context& c) {
  const std::filesystem::path a = c.data_root;
  const std::filesystem::path b = env("AA_ROOT_B").toStdString();

  run_once(c, lead_leaves_work_script);  // lead on A

  use_root(c, b);
  run_once(c, [](Context& c) {
    sign_in_as(c, "lead2", "AA_LEAD2_TOKEN", "lead2 · overseer");
    c.add("lead2 sees nothing of lead's on B", [&c] {
      require_work(c, "", "lead2 on root B");
      leave_work(c, "lead2");
      window()->close();
      return true;
    });
  });

  use_root(c, a);
  qputenv("CA_DASHBOARD_TOKEN", env("AA_LEAD2_TOKEN").toUtf8());
  run_once(c, [](Context& c) {
    c.add("lead2 sees nothing of lead's on A", [&c] {
      if (!window()) return false;
      require(badge_text() == "lead2 · overseer", "lead2 by override");
      require_root_work(c, "", "lead2 on root A");
      require(!pane_exists(c), "lead's browser pane storage on A removed");
      require_user_work("lead2", "lead2 on root A");
      window()->close();
      return true;
    });
  });

  qputenv("CA_DASHBOARD_TOKEN", env("AA_LEAD_TOKEN").toUtf8());
  run_once(c, [](Context& c) {
    c.add("lead gets lead's work back on A", [&c] {
      if (!window()) return false;
      require(badge_text() == "lead · overseer", "lead by override");
      require_work(c, "lead", "lead back on root A");
      window()->close();
      return true;
    });
  });

  use_root(c, b);
  qunsetenv("CA_DASHBOARD_TOKEN");
  run_once(c, [](Context& c) {
    c.add("lead2 still has lead2's work on B", [&c] {
      if (!window()) return false;
      require(!dialog() && badge_text() == "lead2 · overseer", "B's saved token");
      require_work(c, "lead2", "lead2 back on root B");
      require(pane_exists(c), "B's browser pane storage was not another root's to remove");
      window()->close();
      return true;
    });
  });
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  const QStringList args = app.arguments();
  require(args.size() == 5, "usage: account_session_test <mode> <url> <data root> <repo root>");
  const QString mode = args[1];

  Context c;
  c.url = args[2];
  c.data_root = args[3].toStdString();
  c.repo_root = args[4].toStdString();
  c.settings = std::make_unique<SettingsStore>(SettingsStore::default_path(c.data_root));
  c.settings->load();
  require(qEnvironmentVariable(kKeyringEnv) == "off", "the real keyring stays off in this test");
  c.tokens = make_token_store();
  LayoutStore::set_backing_file(LayoutStore::backing_file_for_data_root(c.data_root.string()));

  if (mode == "full") {
    run_once(c, full_script);
  } else if (mode == "profile") {
    require(c.settings->set_account("operator"), "the machine profile's preferences are in use");
    c.local_profile = "operator";
    run_once(c, profile_script);
  } else if (mode == "override") {
    run_once(c, override_script);
  } else if (mode == "saved") {
    // What a sign-in leaves behind, then two starts of the program.
    const auto url = validate_control_url(c.url.toStdString()).url;
    c.tokens->write(QString::fromStdString(account::token_key(c.data_root, url.host, url.port, "lead")),
                    env("AA_LEAD_TOKEN"));
    c.settings->set_string("auth.last_account", "lead");
    run_once(c, saved_script);
    require(c.chooser_quits == 0 && c.windows == 1, "signed in without the chooser");
    expect_request(c, "lead's token is rotated", "AA_LEAD2_TOKEN", "POST", "/accounts",
                   {{"name", "lead"}, {"role", "overseer"}}, 200);
    while (!c.steps.empty()) {
      if (c.steps.front().run()) c.steps.pop_front();
      QApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    run_once(c, stale_script);
    require(c.windows == 1, "the refused token opened no window");
  } else if (mode == "open") {
    run_once(c, open_script);
  } else if (mode == "unreachable") {
    run_once(c, unreachable_script);
    require(c.windows == 0, "no window was built");
    c.tokens = std::make_unique<BrokenTokenStore>(false);
    run_once(c, broken_keyring_script);
  } else if (mode == "handover") {
    run_once(c, lead_leaves_work_script);
    qputenv("CA_DASHBOARD_TOKEN", env("AA_PARTNER_TOKEN").toUtf8());
    run_once(c, handover_script);
  } else if (mode == "bootstrap") {
    run_once(c, bootstrap_script);
  } else if (mode == "remote") {
    run_once(c, remote_script);
  } else if (mode == "late") {
    run_once(c, late_script);
  } else if (mode == "hang") {
    run_once(c, hang_script);
  } else if (mode == "override-down") {
    run_once(c, override_down_script);
  } else if (mode == "override-remote") {
    run_once(c, override_remote_script);
    // Someone has signed in on this root, so the next start asks the server first.
    ApiClient api(c.data_root);
    require(accounts_expected(api.auth(), *c.settings), "a root someone signed in on expects accounts");
  } else if (mode == "roots") {
    two_roots(c);
  } else if (mode == "owned") {
    const auto url = validate_control_url(c.url.toStdString()).url;
    ServerLauncher launcher(env("AA_APP_ROOT").toStdString(), url.host, url.port, c.data_root);
    bool ready = false;
    QObject::connect(&launcher, &ServerLauncher::server_ready, qApp, [&ready](bool ours) { ready = ours; });
    launcher.ensure_running();
    const QDeadlineTimer deadline(20000);
    while (!ready && !deadline.hasExpired()) QApplication::processEvents(QEventLoop::AllEvents, 50);
    require(ready, "the dashboard's own server started");
    c.launcher = &launcher;
    run_once(c, owned_script);
    c.launcher = nullptr;
  } else if (mode == "moved") {
    c.tokens = std::make_unique<BrokenTokenStore>(true);
    run_once(c, moved_script);
  } else {
    fail("unknown mode " + mode.toStdString());
  }
  std::cout << "account session (" << mode.toStdString() << "): OK" << std::endl;
  return EXIT_SUCCESS;
}
