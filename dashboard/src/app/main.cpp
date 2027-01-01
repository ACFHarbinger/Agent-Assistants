#include <QApplication>
#include <QDialog>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPixmap>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>

#include "app/account_session.hpp"
#include "app/dashboard_logging.hpp"
#include "app/image_limits.hpp"
#include "app/local_login_window.hpp"
#include "app/main_window.hpp"
#include "ui/frame/middle_autoscroll.hpp"
#include "app/session_state.hpp"
#include "core/local_account.hpp"
#include "app/server_launcher.hpp"
#include "app/single_instance.hpp"
#include "net/api_client.hpp"
#include "core/account.hpp"
#include "core/auth.hpp"
#include "core/ca_control.hpp"
#include "core/server_config.hpp"
#include "core/settings_store.hpp"
#include "core/url_policy.hpp"
#include "net/token_store.hpp"
#include "ui/frame/layout_store.hpp"
#include "screens/server/server_core.hpp"

namespace {

void install_qt_runtime_filters() {
  // NVIDIA cannot allocate GBM buffers for Chromium. Ask for Vulkan before Qt
  // WebEngine probes GBM and prints the fallback warning. Tests/users can still
  // set QTWEBENGINE_CHROMIUM_FLAGS themselves.
  if (!qEnvironmentVariableIsSet("QTWEBENGINE_CHROMIUM_FLAGS")) {
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
            "--use-gl=angle --enable-features=Vulkan --use-vulkan=native");
  }
  // The fixed noise filters and the stderr handler; logging.level and logging.to_file adjust
  // them once the preferences are read.
  rp::dashboard::dashboard_logging::install_message_handler();
}

}  // namespace

int main(int argc, char* argv[]) {
  QElapsedTimer startup_timer;
  startup_timer.start();

  install_qt_runtime_filters();

  QApplication app(argc, argv);
  rp::dashboard::common::install_middle_autoscroll(app);
  rp::dashboard::allow_large_art_images();
  // libmpv and JSON formatting require C numeric locale after QApplication init.
  std::setlocale(LC_NUMERIC, "C");
  // CA names, so QSettings never shares Rogue Play's ("RoguePlay"/"rogue-play-dashboard").
  app.setApplicationName(rp::dashboard::ca::kApplicationName);
  app.setOrganizationName(rp::dashboard::ca::kOrganizationName);
  app.setDesktopFileName(rp::dashboard::ca::kApplicationName);
  app.setWindowIcon(rp::dashboard::MainWindow::make_app_icon());

  QCommandLineParser parser;
  parser.setApplicationDescription("Native Dashboard: Rogue Play art screens and Agent-Assistants Agents screens (Qt 6 + libmpv)");
  parser.addHelpOption();
  QCommandLineOption no_autostart("no-autostart", "Do not spawn the local Python control server.");
  QCommandLineOption minimized_opt("minimized", "Start minimized for login autostart.");
  QCommandLineOption screen_opt("screen", "Initial screen id or URI (e.g. extract, ca-home).", "uri");
  QCommandLineOption video_opt("video", "Open a local video directly in the Extract screen.", "path");
  QCommandLineOption new_instance("new-instance",
                                  "Start a separate window instead of focusing an existing one.");
  QCommandLineOption measure_startup("measure-startup",
                                     "Print milliseconds from main() to first paint on stdout.");
  QCommandLineOption reset_layout(
      "reset-layout",
      "Clear saved window geometry, last screen, splitter sizes, and per-screen filters/sorts.");
  QCommandLineOption smoke_exit("smoke-exit", "Show window briefly and exit 0 (offscreen smoke).");
  QCommandLineOption screenshot_opt(
      "screenshot", "Grab the window to a PNG after --screenshot-delay ms, then exit.", "png");
  QCommandLineOption screenshot_delay_opt("screenshot-delay",
                                          "Milliseconds before --screenshot grabs (default 1500).",
                                          "ms", "1500");
  parser.addOption(no_autostart);
  parser.addOption(minimized_opt);
  parser.addOption(screen_opt);
  parser.addOption(video_opt);
  parser.addOption(new_instance);
  parser.addOption(measure_startup);
  parser.addOption(reset_layout);
  parser.addOption(smoke_exit);
  parser.addOption(screenshot_opt);
  parser.addOption(screenshot_delay_opt);
  parser.addPositionalArgument("video", "Optional local video path to open in Extract.", "[video]");
  parser.process(app);

  QString requested_video = parser.value(video_opt);
  if (requested_video.isEmpty() && !parser.positionalArguments().isEmpty()) {
    requested_video = parser.positionalArguments().first();
  }
  const QString requested_screen = parser.value(screen_opt);
  const QString screenshot_path = parser.value(screenshot_opt);
  // A one-shot run (smoke or screenshot) never talks to another window or starts a server.
  const bool one_shot = parser.isSet(smoke_exit) || !screenshot_path.isEmpty();

  // The dashboard's own root (CA_HOME, else $ROGUE_PLAY_DATA/ca), as the control server
  // resolves it: settings, layout, PID file and the accounts store live under it. The art
  // screens use the project and its art data from their first activation.
  const std::filesystem::path data_root = rp::dashboard::ca::resolve_data_root();
  const auto app_root = rp::dashboard::resolve_repo_root(
      std::filesystem::current_path(), QCoreApplication::applicationFilePath().toStdString());
  const auto host_root = rp::dashboard::resolve_host_root(app_root);

  // Single-instance handoff: unless a one-shot run or `--new-instance`, focus the
  // already-running dashboard for this data root and forward `--video` / `--screen`.
  // Application Settings > Relaunch starts the new process from this destructor. It is declared
  // before the guard so it runs after the guard has closed (and unlinked) its socket; the new
  // process then binds that socket itself instead of having it removed underneath it.
  struct RelaunchOnExit {
    QString program;
    QStringList arguments;
    bool armed = false;
    ~RelaunchOnExit() {
      if (armed) QProcess::startDetached(program, arguments);
    }
  } relaunch_on_exit{QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1)};
  rp::dashboard::SingleInstanceGuard instance_guard(data_root);
  const bool use_single_instance = !one_shot && !parser.isSet(new_instance);
  std::optional<rp::dashboard::SingleInstancePayload> queued_activation;
  bool main_window_ready = false;
  if (use_single_instance) {
    rp::dashboard::SingleInstancePayload payload;
    payload.video_path = requested_video;
    payload.screen_uri = requested_screen;
    if (instance_guard.try_send_to_existing(payload)) {
      return 0;
    }
    if (!instance_guard.start_listening()) {
      // Another launch won the socket. Hand off if it is answering; otherwise
      // this process must not continue as a second unbound window.
      if (instance_guard.try_send_to_existing(payload)) {
        return 0;
      }
      std::cerr << "could not claim the dashboard single-instance socket\n";
      return 1;
    }
  }

  rp::dashboard::SettingsStore settings(rp::dashboard::SettingsStore::default_path(data_root));
  settings.load();
  // Device preferences, read before anyone signs in. The log file needs a relaunch to change.
  rp::dashboard::dashboard_logging::apply_level(settings.value("logging.level"));
  if (!one_shot && settings.get_bool("logging.to_file", false)) {
    rp::dashboard::dashboard_logging::open_log_file(rp::dashboard::dashboard_logging::log_dir(data_root));
  }

  // A second launch while the account chooser is up brings it forward. Queue
  // --screen / --video until the main window exists; the chooser cannot open them.
  QObject::connect(&instance_guard, &rp::dashboard::SingleInstanceGuard::activation_requested, &app,
                   [&queued_activation, &main_window_ready](const QString& video_path,
                                                            const QString& screen_uri) {
                     if (!main_window_ready) {
                       rp::dashboard::SingleInstancePayload pending;
                       pending.video_path = video_path;
                       pending.screen_uri = screen_uri;
                       queued_activation = pending;
                     }
                     if (QWidget* dialog = QApplication::activeModalWidget()) {
                       dialog->raise();
                       dialog->activateWindow();
                     }
                   });

  int screenshot_status = 0;
  if (!screenshot_path.isEmpty()) {
    bool delay_ok = false;
    const int delay_ms = parser.value(screenshot_delay_opt).toInt(&delay_ok);
    QTimer::singleShot(delay_ok && delay_ms >= 0 ? delay_ms : 1500, &app,
                       [&app, &screenshot_path, &screenshot_status]() {
                         // The account chooser when it is up, else the window.
                         QWidget* target = QApplication::activeModalWidget();
                         for (QWidget* top : QApplication::topLevelWidgets()) {
                           if (!target && top->isVisible() &&
                               qobject_cast<rp::dashboard::MainWindow*>(top)) {
                             target = top;
                           }
                         }
                         const QFileInfo info(screenshot_path);
                         QDir().mkpath(info.absolutePath());
                         const QPixmap shot = target ? target->grab() : QPixmap();
                         if (!shot.isNull() && shot.save(info.absoluteFilePath(), "PNG")) {
                           std::cout << "screenshot=" << info.absoluteFilePath().toStdString()
                                     << " size=" << shot.width() << "x" << shot.height()
                                     << std::endl;
                         } else {
                           std::cerr << "could not write screenshot "
                                     << info.absoluteFilePath().toStdString() << std::endl;
                           screenshot_status = 1;
                         }
                         if (auto* dialog = qobject_cast<QDialog*>(target)) {
                           dialog->reject();
                         } else {
                           app.quit();
                         }
                       });
  }

  // Establish the local profile before reading saved navigation, resetting a
  // layout or starting control. Cancelling leaves the previous session intact.
  rp::dashboard::LocalAccountStore local_accounts(data_root);
  rp::dashboard::LocalAccount signed_in;
  std::string account_layout;
  if (!parser.isSet(smoke_exit)) {
    rp::dashboard::LocalLoginWindow login(local_accounts, settings);
    login.setWindowIcon(rp::dashboard::MainWindow::make_app_icon());
    if (login.exec() != QDialog::Accepted) {
      return screenshot_status;
    }
    signed_in = login.account();
    account_layout = rp::dashboard::account_layout_path(data_root, signed_in.id).string();
  }

  rp::dashboard::common::LayoutStore::set_backing_file(
      account_layout.empty()
          ? rp::dashboard::common::LayoutStore::backing_file_for_data_root(data_root.string())
          : QString::fromStdString(account_layout));
  if (parser.isSet(reset_layout)) {
    rp::dashboard::common::LayoutStore::clear_all();
    rp::dashboard::remove_session_snapshot_file(
        rp::dashboard::session_state_file_path(data_root.string(), account_layout, &settings));
    settings.set_string("ui.last_screen", "overview");
    settings.set_bool("window.has_pos", false);
    settings.set_bool("window.maximized", false);
    settings.set_int("window.width", 1360);
    settings.set_int("window.height", 860);
    settings.save();
  }

  rp::dashboard::ApiClient api(data_root);
  // The Server screen (lane 29) persists its launch form under server.*; aim the API
  // client at the saved endpoint (a wildcard bind is dialled on loopback; default port
  // 8878) unless the operator pinned one via CA_CONTROL_URL (or Rogue Play's older
  // ROGUE_PLAY_CONTROL_URL). Always set it, so the client never falls back on its own
  // environment lookup. One control server serves both screen groups.
  const rp::dashboard::server::ServerFormState server_form =
      rp::dashboard::server::load_server_form(&settings);
  const std::string form_url =
      "http://" +
      rp::dashboard::url_host(rp::dashboard::connect_host_for_bind(server_form.options.host)) +
      ":" + std::to_string(server_form.options.port);
  std::string pinned = qgetenv(rp::dashboard::ca::kControlUrlEnv).toStdString();
  if (pinned.empty()) pinned = qgetenv("ROGUE_PLAY_CONTROL_URL").toStdString();
  std::string url_warning;
  const std::string control_url =
      rp::dashboard::ca::choose_control_url(pinned, form_url, &url_warning);
  if (!url_warning.empty()) std::cerr << url_warning << "\n";
  api.set_base_url(control_url);
  const auto& url = api.base_url();

  std::optional<rp::dashboard::NavigationRequest> initial_nav;
  if (!requested_video.isEmpty()) {
    initial_nav = rp::dashboard::NavigationRequest{
        "extract", {{"video", requested_video.toStdString()}}};
  } else if (!requested_screen.isEmpty()) {
    initial_nav = rp::dashboard::parse_navigation_uri(requested_screen.toStdString());
  }

  rp::dashboard::ServerLauncher launcher(app_root, url.host, url.port, data_root);
  launcher.set_options(server_form.options);
  // Lane 29: auto-start is opt-in via the Server screen's persisted setting
  // (default off); --no-autostart still forces it off for this run.
  const bool auto_start_server = server_form.auto_start && !parser.isSet(no_autostart) && !one_shot;

  // With accounts (on this machine, or signed in to before), the server has to answer before
  // anyone can sign in, so it is started first. Otherwise it starts after the window has
  // painted, as before.
  const bool sign_in_first = rp::dashboard::accounts_expected(api.auth(), settings);
  if (auto_start_server && sign_in_first) launcher.ensure_running();

  const bool print_startup =
      parser.isSet(measure_startup) ||
      (std::getenv("ROGUE_PLAY_MEASURE_STARTUP") != nullptr &&
       std::string(std::getenv("ROGUE_PLAY_MEASURE_STARTUP")) == "1");

  bool first_window = true;
  rp::dashboard::AccountApp account_app;
  account_app.data_root = data_root;
  account_app.local_profile = signed_in.id;
  account_app.control_url = control_url;
  // --screenshot closes whatever it grabbed, so it may show the chooser; --smoke-exit may not.
  account_app.interactive = !parser.isSet(smoke_exit);
  account_app.expect_server = auto_start_server && sign_in_first;
  // A pinned URL is what is polled, not what the launcher would start.
  if (pinned.empty()) account_app.start_server = [&launcher]() { launcher.ensure_running(); };
  account_app.make_window = [&](rp::dashboard::ApiClient& client) -> std::unique_ptr<QMainWindow> {
    auto window = std::make_unique<rp::dashboard::MainWindow>(
        &client, &settings, &launcher, data_root.string(), host_root.string(),
        first_window ? initial_nav : std::nullopt, rp::dashboard::resolve_data_root().string(),
        account_layout);
    if (!signed_in.id.empty()) window->set_local_operator(&local_accounts, signed_in);
    if (use_single_instance) {
      QObject::connect(&instance_guard, &rp::dashboard::SingleInstanceGuard::activation_requested,
                       window.get(), &rp::dashboard::MainWindow::activate_from_external);
      main_window_ready = true;
      if (queued_activation) {
        window->activate_from_external(queued_activation->video_path, queued_activation->screen_uri);
        queued_activation.reset();
      }
    }
    if (first_window && print_startup) {
      QObject::connect(window.get(), &rp::dashboard::MainWindow::first_painted, &app, [&startup_timer]() {
        std::cout << "startup_first_paint_ms=" << startup_timer.elapsed() << std::endl;
      });
    }
    if (parser.isSet(minimized_opt) && !one_shot) {
      window->showMinimized();
    } else {
      window->show();
    }
    if (first_window && auto_start_server && !sign_in_first) {
      // Defer server launch by one event-loop turn so the window paints immediately.
      QTimer::singleShot(0, &launcher, &rp::dashboard::ServerLauncher::ensure_running);
    } else if (!parser.isSet(smoke_exit)) {
      QTimer::singleShot(0, window.get(), &rp::dashboard::MainWindow::check_control_health);
    }
    if (first_window && parser.isSet(smoke_exit)) {
      QTimer::singleShot(100, &app, &QApplication::quit);
    }
    first_window = false;
    return window;
  };

  const auto tokens = rp::dashboard::make_token_store();
  const int code = rp::dashboard::run_account_app(account_app, settings, *tokens);
  launcher.stop_if_owned();
  relaunch_on_exit.armed = app.property("dashboardRelaunch").toBool();
  return code != 0 ? code : screenshot_status;
}
