#include "app/account_session.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEvent>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPixmapCache>
#include <QSettings>
#include <QTimer>

#include <system_error>

#include "app/account_badge.hpp"
#include "app/login_dialog.hpp"
#include "core/account.hpp"
#include "core/ca_control.hpp"
#include "net/account_probe.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard {

namespace {

using Kind = account::HealthIdentity::Kind;
constexpr int kServerStartWaitMs = 10000;

struct Gate {
  bool choose = false;  // skip the override and the saved token: ask the person
  QString message;      // why the chooser is back
};

QString key_for(const AccountApp& app, const ParsedControlUrl& url, const std::string& name) {
  return QString::fromStdString(account::token_key(app.data_root, url.host, url.port, name));
}

// The stores the screens write their per-person work to (review/, search/).
void move_account_work(const std::string& name, bool aside) {
  if (name.empty()) return;
  const QString prefix = QStringLiteral("set-aside/") +
                         QString::fromLatin1(QByteArray::fromStdString(name).toHex()) + QLatin1Char('/');
  const auto move = [&](QSettings& settings) {
    for (const QString& key : settings.allKeys()) {
      const bool live = key.startsWith(QLatin1String("review/positions/")) ||
                        key.startsWith(QLatin1String("rp.dashboard.mediaMeta.")) ||
                        key == QLatin1String("search.queryPresets");
      if (aside ? !live : !key.startsWith(prefix)) continue;
      settings.setValue(aside ? prefix + key : key.mid(prefix.size()), settings.value(key));
      settings.remove(key);
    }
    settings.sync();
  };
  QSettings general;
  move(general);
  QSettings search(QCoreApplication::organizationName(),
                   QCoreApplication::applicationName() + QStringLiteral("-search"));
  move(search);
}

AuthResolution signed_in(const std::string& token, const account::HealthIdentity& who) {
  bring_back_account_work(who.name);
  AuthResolution auth;
  auth.accounts_initialized = true;
  auth.authorization_header = "Bearer " + token;
  auth.account_name = who.name;
  auth.role = who.role;
  return auth;
}

AuthResolution local_session() {
  AuthResolution auth;
  auth.account_name = account::kLocalIdentity;
  return auth;
}

void remember(SettingsStore& settings, const std::string& name) {
  settings.set_string(account::kProfilesSetting,
                      account::add_profile(settings.get_string(account::kProfilesSetting, ""), name));
  settings.set_string(account::kLastAccountSetting, name);
  settings.save();
}

// Gives `api` its session. False: the person quit.
bool sign_in(const AccountApp& app, SettingsStore& settings, TokenStore& tokens, ApiClient& api, const Gate& gate) {
  const ParsedControlUrl url = api.base_url();
  const bool accounts_here = api.auth().accounts_initialized;  // a stat, no more

  account::HealthIdentity who = probe_identity_now(url, {});
  if (app.expect_server) {
    const QDeadlineTimer deadline(kServerStartWaitMs);
    while (who.kind == Kind::kUnreachable && !deadline.hasExpired()) {
      QEventLoop pause;
      QTimer::singleShot(200, &pause, &QEventLoop::quit);
      pause.exec();
      who = probe_identity_now(url, {});
    }
  }
  if (who.kind == Kind::kNoAccounts) {
    api.set_session(local_session());
    return true;
  }
  // No server and no accounts on this machine: start as before accounts existed.
  if ((who.kind == Kind::kUnreachable || who.kind == Kind::kNotControl) && !accounts_here && !gate.choose) {
    return true;
  }

  QString message = gate.message;
  if (who.kind == Kind::kSignInNeeded && !gate.choose) {
    const std::string override_token = account::clean_token(qgetenv(ca::kDashboardTokenEnv).toStdString());
    const std::string last = settings.get_string(account::kLastAccountSetting, "");
    if (!override_token.empty()) {
      const auto result = probe_identity_now(url, QString::fromStdString(override_token));
      if (result.kind == Kind::kSignedIn) {
        api.set_session(signed_in(override_token, result));
        return true;
      }
      message = QStringLiteral("CA_DASHBOARD_TOKEN was not accepted.");
    } else if (account::valid_account_name(last)) {
      const QString key = key_for(app, url, last);
      const QString token = tokens.read(key);
      if (!token.isEmpty()) {
        const auto result = probe_identity_now(url, token);
        if (result.kind == Kind::kSignedIn) {
          api.set_session(signed_in(token.toStdString(), result));
          return true;
        }
        if (result.kind == Kind::kSignInNeeded) {
          tokens.remove(key);
          message = QStringLiteral("The saved token for %1 was not accepted (rotated, or the account is disabled).")
                        .arg(QString::fromStdString(last));
        }
      }
    }
  }

  if (!app.interactive) {
    AuthResolution nobody;
    nobody.accounts_initialized = true;
    api.set_session(nobody);
    return true;
  }

  LoginDialog::Options options;
  options.url = url;
  for (const auto& name : account::parse_profiles(settings.get_string(account::kProfilesSetting, ""))) {
    options.profiles << QString::fromStdString(name);
  }
  options.preselect = QString::fromStdString(settings.get_string(account::kLastAccountSetting, ""));
  options.message = message;
  options.saved_token = [&](const QString& name) { return tokens.read(key_for(app, url, name.toStdString())); };
  options.forget_token = [&](const QString& name) { tokens.remove(key_for(app, url, name.toStdString())); };
  options.start_server = app.start_server;
  if (!tokens.persistent()) options.storage_note = tokens.unavailable_reason();

  LoginDialog dialog(std::move(options));
  if (dialog.exec() != QDialog::Accepted) return false;
  const account::HealthIdentity& result = dialog.identity();
  if (result.kind != Kind::kSignedIn) {
    api.set_session(local_session());
    return true;
  }
  const std::string previous = settings.get_string(account::kLastAccountSetting, "");
  if (!previous.empty() && previous != result.name) {
    set_aside_account_work(previous);  // the last run ended without a switch or log out
    clear_account_state(app.data_root);
  }
  tokens.write(key_for(app, url, result.name), dialog.token());
  remember(settings, result.name);
  api.set_session(signed_in(dialog.token().toStdString(), result));
  return true;
}

}  // namespace

void set_aside_account_work(const std::string& name) { move_account_work(name, true); }

void bring_back_account_work(const std::string& name) { move_account_work(name, false); }

void clear_account_state(const std::filesystem::path& data_root) {
  QPixmapCache::clear();
  if (!data_root.empty()) {
    std::error_code ec;
    std::filesystem::remove_all(data_root / "dashboard" / "browser-pane", ec);
  }
  auto layout = common::LayoutStore::make_settings();
  layout->remove(QStringLiteral("layout/nav"));
  layout->remove(QStringLiteral("layout/screens"));
  layout->sync();
}

int run_account_app(const AccountApp& app, SettingsStore& settings, TokenStore& tokens) {
  enum class Next { kQuit, kSwitch, kLogOut, kRejected };
  Gate gate;
  AccountApp run = app;
  for (;;) {
    // Closing the chooser, or the old window, is not quitting the program.
    QGuiApplication::setQuitOnLastWindowClosed(false);
    ApiClient api(run.data_root);
    api.set_base_url(run.control_url);
    if (!sign_in(run, settings, tokens, api, gate)) return 0;
    api.watch_session(run.interactive);

    Next next = Next::kQuit;
    std::unique_ptr<QMainWindow> window = run.make_window(api);
    const auto leave = [&next, &window](Next how) {
      if (next != Next::kQuit) return;
      QGuiApplication::setQuitOnLastWindowClosed(false);
      // close() lets a screen with unsaved work ask. A refusal keeps the signed-in window,
      // except after a rejected token: that session is over either way.
      if (!window->close() && how != Next::kRejected) {
        QGuiApplication::setQuitOnLastWindowClosed(true);
        return;
      }
      next = how;
      QCoreApplication::exit(0);
    };
    if (auto* badge = window->findChild<AccountBadge*>()) {
      QObject::connect(badge, &AccountBadge::switch_requested, window.get(),
                       [&leave] { leave(Next::kSwitch); }, Qt::QueuedConnection);
      QObject::connect(badge, &AccountBadge::logout_requested, window.get(),
                       [&leave] { leave(Next::kLogOut); }, Qt::QueuedConnection);
    }
    QObject::connect(&api, &ApiClient::session_rejected, window.get(),
                     [&leave] { leave(Next::kRejected); }, Qt::QueuedConnection);
    QGuiApplication::setQuitOnLastWindowClosed(true);
    const int code = QCoreApplication::exec();
    if (next == Next::kQuit) return code;

    const AuthResolution old = api.auth();
    window.reset();  // every screen, and every header it copied, goes with it
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    set_aside_account_work(old.account_name);
    clear_account_state(run.data_root);

    gate = Gate{};
    gate.choose = true;
    const std::string token = old.authorization_header.size() > 7 ? old.authorization_header.substr(7) : "";
    const QString key = key_for(run, api.base_url(), old.account_name);
    if (next == Next::kLogOut) {
      tokens.remove(key);
      settings.set_string(account::kLastAccountSetting, "");
      settings.save();
    } else if (next == Next::kRejected) {
      if (token.empty()) {
        gate.choose = false;  // nobody was signed in: a saved token may still do
      } else {
        // Drop the saved copy only if it is the token that was refused.
        if (tokens.read(key) == QString::fromStdString(token)) tokens.remove(key);
        gate.message = QStringLiteral(
            "Your session ended: the server no longer accepts this token (rotated, or the account was disabled).");
      }
    }
    run.expect_server = false;
  }
}

}  // namespace rp::dashboard
