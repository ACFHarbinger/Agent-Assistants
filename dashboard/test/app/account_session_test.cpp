// Drives sign-in, switch, log out and a rejected token through the real chooser, window and
// badge (app/account_session). Started by run_account_session_test.py, which serves a
// throwaway control server with test accounts and checks what reached it. Tokens come in
// through the environment and are never printed.

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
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
  int windows = 0;
  int chooser_quits = 0;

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
    screenshot(window(), "badge-overseer.png");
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
  c.add("the partner badge says what it cannot do", [] {
    auto* badge = window()->findChild<AccountBadge*>();
    require(badge->toolTip().contains("need an overseer"), "partner tooltip");
    screenshot(window(), "badge-partner.png");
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
  app.make_window = [&c](ApiClient& api) -> std::unique_ptr<QMainWindow> {
    c.api = &api;
    ++c.windows;
    auto main = std::make_unique<MainWindow>(&api, c.settings.get(), nullptr, c.data_root.string(), c.repo_root,
                                             std::nullopt, (c.data_root / "screens").string());
    main->resize(1280, 800);
    main->show();
    QTimer::singleShot(0, main.get(), &MainWindow::check_control_health);
    return main;
  };
  const int code = run_account_app(app, *c.settings, *c.tokens);
  require(code == 0, "exit code " + std::to_string(code));
  require(c.steps.empty(), std::string("ended early, before: ") + (c.steps.empty() ? "" : c.steps.front().what));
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
  } else {
    fail("unknown mode " + mode.toStdString());
  }
  std::cout << "account session (" << mode.toStdString() << "): OK" << std::endl;
  return EXIT_SUCCESS;
}
