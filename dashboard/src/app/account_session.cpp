#include "app/account_session.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEvent>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPixmapCache>
#include <QSettings>
#include <QStatusBar>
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
  bool choose = false;         // skip the override and the saved token: ask the person
  bool accounts_seen = false;  // a server has said it has accounts: ask before showing a window
  QString message;             // why the chooser is back
};

QString key_for(const AccountApp& app, const ParsedControlUrl& url, const std::string& name) {
  return QString::fromStdString(account::token_key(app.data_root, url.host, url.port, name));
}

// The account whose work is under the live keys. It is kept beside that work, not with the
// sign-in settings, because it must hold however the last run ended and whoever signs in next.
constexpr const char* kWorkOwnerKey = "account-work/owner";

// SettingsStore keys that hold what a person was doing, not how this machine is set up.
constexpr const char* kAccountStoreKeys[] = {"ui.last_screen", "extract.screen_session_v1", "extract.last_browse_dir",
                                             "ca.board.workspace", "ca.terminals.workspace"};

// What the screens keep in QSettings for the person using them: review drafts and positions,
// search presets, Atlas saved views and the orchestration form.
bool is_account_work(const QString& key) {
  return key.startsWith(QLatin1String("review/positions/")) ||
         key.startsWith(QLatin1String("rp.dashboard.mediaMeta.")) || key == QLatin1String("search.queryPresets") ||
         key.startsWith(QLatin1String("atlas/saved_views/")) || key.startsWith(QLatin1String("ca_orchestrate/"));
}

// Moves `name`'s work out of every screen's sight (`aside`), or brings it back.
void move_account_work(const std::string& name, bool aside, SettingsStore& store) {
  if (name.empty()) return;
  const QString tag = QString::fromLatin1(QByteArray::fromStdString(name).toHex()) + QLatin1Char('/');
  const QString prefix = QStringLiteral("set-aside/") + tag;
  const auto move = [&](QSettings& settings) {
    for (const QString& key : settings.allKeys()) {
      if (aside ? !is_account_work(key) : !key.startsWith(prefix)) continue;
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
  const auto layout = common::LayoutStore::make_settings();
  move(*layout);

  for (const char* key : kAccountStoreKeys) {
    const QString held = QStringLiteral("set-aside-store/") + tag + QLatin1String(key);
    if (aside && store.contains(key)) {
      general.setValue(held, QString::fromStdString(store.get_string(key)));
      store.remove(key);
    } else if (!aside && general.contains(held)) {
      store.set_string(key, general.value(held).toString().toStdString());
      general.remove(held);
    }
  }
  general.sync();
  store.save();
}

std::string work_owner() { return QSettings().value(QLatin1String(kWorkOwnerKey)).toString().toStdString(); }

// The account leaves: its work is set aside and what it leaves behind is removed.
void release_account_work(const std::filesystem::path& data_root, SettingsStore& settings) {
  const std::string owner = work_owner();
  if (owner.empty()) return;
  move_account_work(owner, true, settings);
  clear_account_state(data_root);
  QSettings().remove(QLatin1String(kWorkOwnerKey));
}

// Every way of signing in ends here. Another account's work, left by a run that ended without
// a switch or log out, is set aside first. Work nobody owns (made before accounts existed)
// stays and becomes this account's.
AuthResolution signed_in(const AccountApp& app, SettingsStore& settings, const std::string& token,
                         const account::HealthIdentity& who) {
  const std::string owner = work_owner();
  if (!owner.empty() && owner != who.name) release_account_work(app.data_root, settings);
  move_account_work(who.name, false, settings);
  QSettings().setValue(QLatin1String(kWorkOwnerKey), QString::fromStdString(who.name));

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

// Gives `api` its session. False: the person quit. `notice` is something the window should
// tell the person.
bool sign_in(const AccountApp& app, SettingsStore& settings, TokenStore& tokens, ApiClient& api, const Gate& gate,
             QString& notice) {
  const ParsedControlUrl url = api.base_url();
  const std::string override_token = account::clean_token(qgetenv(ca::kDashboardTokenEnv).toStdString());
  const auto profiles = account::parse_profiles(settings.get_string(account::kProfilesSetting, ""));
  // Nothing says there are accounts: show the window at once, without asking a server first,
  // as before accounts existed. Its health check brings the chooser if the server has them.
  const bool accounts_expected = gate.choose || gate.accounts_seen || api.auth().accounts_initialized ||
                                 !override_token.empty() || !profiles.empty();
  if (!accounts_expected) {
    api.set_session(local_session());
    return true;
  }

  bool wait_for_server = app.expect_server;
  for (;;) {
    account::HealthIdentity who = probe_identity_now(url, {});
    if (wait_for_server) {
      const QDeadlineTimer deadline(kServerStartWaitMs);
      while (who.kind == Kind::kUnreachable && !deadline.hasExpired()) {
        QEventLoop pause;
        QTimer::singleShot(200, &pause, &QEventLoop::quit);
        pause.exec();
        who = probe_identity_now(url, {});
      }
      wait_for_server = false;
    }
    if (who.kind == Kind::kNoAccounts) {
      api.set_session(local_session());
      return true;
    }

    QString message = gate.message;
    if (who.kind == Kind::kSignInNeeded && !gate.choose) {
      const std::string last = settings.get_string(account::kLastAccountSetting, "");
      if (!override_token.empty()) {
        const auto result = probe_identity_now(url, QString::fromStdString(override_token));
        if (result.kind == Kind::kSignedIn) {
          api.set_session(signed_in(app, settings, override_token, result));
          return true;
        }
        message = QStringLiteral("CA_DASHBOARD_TOKEN was not accepted.");
      } else if (account::valid_account_name(last)) {
        const QString key = key_for(app, url, last);
        const QString token = tokens.read(key);
        if (!token.isEmpty()) {
          const auto result = probe_identity_now(url, token);
          if (result.kind == Kind::kSignedIn) {
            api.set_session(signed_in(app, settings, token.toStdString(), result));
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
    for (const auto& name : profiles) options.profiles << QString::fromStdString(name);
    options.preselect = QString::fromStdString(settings.get_string(account::kLastAccountSetting, ""));
    options.message = message;
    options.saved_token = [&](const QString& name) { return tokens.read(key_for(app, url, name.toStdString())); };
    options.forget_token = [&](const QString& name) { tokens.remove(key_for(app, url, name.toStdString())); };
    options.start_server = app.start_server;
    // The server did not answer, so the override and the saved token have not been tried.
    options.hand_back_when_answered =
        !gate.choose && (who.kind == Kind::kUnreachable || who.kind == Kind::kNotControl);
    tokens.check();  // the chooser must not promise a keyring that does not work
    if (!tokens.persistent()) options.storage_note = tokens.unavailable_reason();

    LoginDialog dialog(std::move(options));
    const int answer = dialog.exec();
    if (answer == LoginDialog::kServerAnswered) continue;
    if (answer != QDialog::Accepted) return false;
    const account::HealthIdentity& result = dialog.identity();
    if (result.kind != Kind::kSignedIn) {
      api.set_session(local_session());
      return true;
    }
    const bool promised = tokens.persistent();
    tokens.write(key_for(app, url, result.name), dialog.token());
    if (promised && !tokens.persistent()) {
      notice = tokens.unavailable_reason() + QStringLiteral(" The token is kept only until the dashboard closes.");
    }
    remember(settings, result.name);
    api.set_session(signed_in(app, settings, dialog.token().toStdString(), result));
    return true;
  }
}

}  // namespace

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
    QString notice;
    if (!sign_in(run, settings, tokens, api, gate, notice)) return 0;
    const ParsedControlUrl signed_url = api.base_url();
    api.watch_session(run.interactive);

    Next next = Next::kQuit;
    std::unique_ptr<QMainWindow> window = run.make_window(api);
    if (!notice.isEmpty()) window->statusBar()->showMessage(notice, 30000);
    const auto leave = [&next, &window](Next how) {
      if (next != Next::kQuit) return;
      QGuiApplication::setQuitOnLastWindowClosed(false);
      // close() lets a screen with unsaved work ask. A refusal keeps the signed-in window,
      // except after a rejected token: that session is over either way.
      window->setProperty(kAccountChangeProperty, true);
      if (!window->close() && how != Next::kRejected) {
        window->setProperty(kAccountChangeProperty, false);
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
    const ParsedControlUrl new_url = api.base_url();  // the Server screen may have moved it
    window.reset();  // every screen, and every header it copied, goes with it
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    // A window nobody was signed in to has no account's work: it stays where it is.
    if (!old.role.empty()) release_account_work(run.data_root, settings);

    gate = Gate{};
    gate.choose = true;
    gate.accounts_seen = true;
    run.control_url = new_url.origin;
    const std::string token = old.authorization_header.size() > 7 ? old.authorization_header.substr(7) : "";
    const QString key = key_for(run, signed_url, old.account_name);
    if (next == Next::kLogOut) {
      tokens.remove(key);
      settings.set_string(account::kLastAccountSetting, "");
      settings.save();
    } else if (next == Next::kRejected) {
      if (token.empty()) {
        gate.choose = false;  // nobody was signed in, or the address moved: a saved token may still do
        if (new_url.origin != signed_url.origin) {
          gate.message = QStringLiteral("The control server address changed. Sign in to the server there.");
        }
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
