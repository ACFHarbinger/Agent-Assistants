// Pictures of every screen and of the two shell dialogs, for comparing before and after a
// change to the look. Run by hand; not a test.
//
//   build/debug/screen_capture --out ~/RoguePlay-Data/screenshots/<name>/ui-overhaul --label before
//       [--screens tasks,jobs | none]  [--themes velvet,obsidian,parchment]  [--scales 1.0,2.0]
//       [--sizes 1280x800]  [--dialogs]  [--settle-ms 400]
//
// Without --screens it takes every registered screen; "none" with --dialogs takes the command
// palette and the shortcut help alone.
//
// The app runs offscreen with no server (the closed port every test program gets), an empty
// data folder and a home of its own, so the pictures show empty states and no project file.
// Areas drawn by the GPU (3D views, web pages, video) come out blank. --out must be outside
// every git checkout. Each run writes <out>/<label>/manifest.tsv: one row per picture with
// what navigate_to() answered, so a refused screen is not read as the screen.
//
// Two runs of one build give the same pictures, but for a screen that prints the time
// (Agents > Overview's "Updated 19:22:10"). Compare two runs with `just harness::shots-diff`.
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPixmap>
#include <QRegularExpression>
#include <QTextStream>
#include <QTimer>

#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/file.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <clocale>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/command_palette_dialog.hpp"
#include "app/main_window.hpp"
#include "app/shortcut_help_dialog.hpp"
#include "core/command_palette.hpp"
#include "core/settings_store.hpp"
#include "net/api_client.hpp"
#include "support/isolated_settings.hpp"
#include "ui/frame/screen_status_strip.hpp"

using namespace rp::dashboard;
namespace fs = std::filesystem;

namespace {

struct Options {
  QString out;
  QString label = QStringLiteral("capture");
  QStringList screens;
  QStringList themes{QStringLiteral("velvet")};
  QStringList scales{QStringLiteral("1.0")};
  QStringList sizes{QStringLiteral("1280x800")};
  bool dialogs = false;
  int settle_ms = 400;
};

fs::path g_world;  // the throwaway home and data folder, once made

[[noreturn]] void stop(const QString& why) {
  std::fprintf(stderr, "screen_capture: %s\n", qPrintable(why));
  std::error_code ec;
  if (!g_world.empty()) fs::remove_all(g_world, ec);
  std::exit(2);
}

Options parse(const QStringList& args) {
  Options o;
  for (int i = 1; i < args.size(); ++i) {
    const QString& a = args[i];
    if (a == QStringLiteral("--dialogs")) {
      o.dialogs = true;
      continue;
    }
    if (i + 1 >= args.size()) stop(a + QStringLiteral(" needs a value"));
    const QString value = args[++i];
    const QStringList list = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (a == QStringLiteral("--out")) o.out = value;
    else if (a == QStringLiteral("--label")) o.label = value;
    else if (a == QStringLiteral("--screens")) o.screens = list;
    else if (a == QStringLiteral("--themes")) o.themes = list;
    else if (a == QStringLiteral("--scales")) o.scales = list;
    else if (a == QStringLiteral("--sizes")) o.sizes = list;
    else if (a == QStringLiteral("--settle-ms")) o.settle_ms = value.toInt();
    else stop(QStringLiteral("unknown option ") + a);
  }
  static const QRegularExpression size(QStringLiteral("^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$"));
  for (const QString& s : o.sizes) {
    if (!size.match(s).hasMatch()) stop(QStringLiteral("a size is written 1280x800, not ") + s);
  }
  return o;
}

// Pictures of the app never go into a checkout: not this one, a worktree or a submodule.
void refuse_checkout(const QString& out) {
  if (out.isEmpty() || !QDir::isAbsolutePath(out)) stop(QStringLiteral("--out must be an absolute folder"));
  for (fs::path at = fs::weakly_canonical(out.toStdString()); !at.empty(); at = at.parent_path()) {
    std::error_code ec;
    if (fs::exists(at / ".git", ec)) {
      stop(QStringLiteral("--out is inside the git checkout ") + QString::fromStdString(at.string()));
    }
    if (at == at.root_path()) break;
  }
}

// A home, data folder and working directory that hold nothing, so no screen finds a real file.
// Always the same path, because some screens print it; hence one run at a time.
fs::path empty_world() {
  const fs::path root = fs::temp_directory_path() / "ca-screen-capture";
  const int lock = ::open((root.string() + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lock < 0 || ::flock(lock, LOCK_EX | LOCK_NB) != 0) stop(QStringLiteral("another capture is running"));
  std::error_code ec;
  fs::remove_all(root, ec);  // what a run that was killed left behind; held until exit, never closed
  for (const char* dir : {"home", "data", "repo", "config", "cache", "share"}) fs::create_directories(root / dir, ec);
  qputenv("HOME", (root / "home").string().c_str());
  qputenv("CA_HOME", (root / "home" / ".coding-assistants").string().c_str());
  qputenv("ROGUE_PLAY_DATA", (root / "data").string().c_str());
  qputenv("XDG_CONFIG_HOME", (root / "config").string().c_str());
  qputenv("XDG_CACHE_HOME", (root / "cache").string().c_str());
  qputenv("XDG_DATA_HOME", (root / "share").string().c_str());
  for (const char* name : {"ROGUE_PLAY_HOST_ROOT", "ROGUE_PLAY_REPO", "RP_ATLAS_MODELS_DIR",
                           "ROGUE_PLAY_PIPELINE_PYTHON", "ROGUE_PLAY_DASHBOARD_TOKEN"}) {
    qunsetenv(name);
  }
  fs::current_path(root / "repo", ec);
  g_world = root;
  return root;
}

// Error texts name the server's address, and the closed port every test program is given
// changes from run to run. Port 1 is privileged, so no program of the person's listens there:
// the same refusal, with the same text each time. A runner's own server (CA_TEST_CONTROL_URL)
// is left alone.
void use_fixed_closed_port() {
  if (!qEnvironmentVariableIsEmpty("CA_TEST_CONTROL_URL")) return;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(1);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  const bool answered = fd >= 0 && ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
  if (fd >= 0) ::close(fd);
  if (answered) stop(QStringLiteral("something answers on 127.0.0.1:1; not capturing against it"));
  qputenv("CA_CONTROL_URL", "http://127.0.0.1:1");
}

// Waits until no status strip under `widget` says Loading, or `limit_ms` has passed.
int settle(QWidget* widget, int limit_ms) {
  QElapsedTimer clock;
  clock.start();
  for (;;) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
    bool loading = false;
    for (const auto* strip : widget->findChildren<common::ScreenStatusStrip*>()) {
      loading = loading || strip->state() == common::ScreenStatusStrip::State::Loading;
    }
    if ((!loading && clock.elapsed() >= 60) || clock.elapsed() >= limit_ms) return static_cast<int>(clock.elapsed());
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
  QStringList arguments;
  for (int i = 0; i < argc; ++i) arguments << QString::fromLocal8Bit(argv[i]);
  const Options o = parse(arguments);
  refuse_checkout(o.out);  // before anything is made or opened
  const fs::path root = empty_world();
  use_fixed_closed_port();
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  QApplication::setCursorFlashTime(0);  // a blinking caret would make two runs differ
  const QDir folder(QDir(o.out).filePath(o.label));
  if (!folder.mkpath(QStringLiteral("."))) stop(QStringLiteral("cannot create ") + folder.path());
  QFile manifest_file(folder.filePath(QStringLiteral("manifest.tsv")));
  if (!manifest_file.open(QIODevice::WriteOnly | QIODevice::Text)) stop(QStringLiteral("cannot write the manifest"));
  QTextStream manifest(&manifest_file);
  manifest << "file\tasked\ttheme\tscale\tasked_size\tpixels\topened\tshown\twaited_ms\n";

  int saved = 0;
  {
    SettingsStore settings(SettingsStore::default_path(root / "data"));
    ApiClient api(root / "data");
    MainWindow window(&api, &settings, nullptr, (root / "data").string(), (root / "repo").string());
    window.show();

    // A dialog a screen opens by itself would stop the loop; close it and carry on.
    QTimer unblock;
    QObject::connect(&unblock, &QTimer::timeout, &window, [&window] {
      QWidget* modal = QApplication::activeModalWidget();
      if (modal && modal != window.active_command_palette() && modal != window.active_shortcut_help()) modal->close();
    });
    unblock.start(250);

    QStringList screens = o.screens;
    if (screens == QStringList{QStringLiteral("none")}) {
      screens.clear();  // the dialogs alone
    } else if (screens.isEmpty()) {
      // Every registered screen, as the command palette lists them; not the sidebar's choice.
      for (const auto& entry : window.collect_palette_entries()) {
        if (entry.kind == PaletteKind::ScreenJump && !entry.screen_id.empty()) {
          screens << QString::fromStdString(entry.screen_id);
        }
      }
      screens.removeDuplicates();
    }

    const auto save = [&](QWidget* what, const QString& name, const QString& theme, const QString& scale,
                          const QString& size, bool opened, int waited) {
      const QPixmap picture = what->grab();
      const QString file = QStringLiteral("%1__%2__%3__s%4.png")
                               .arg(QString(name).replace(QLatin1Char('/'), QLatin1Char('_')), theme, size)
                               .arg(qRound(scale.toDouble() * 100));
      if (!picture.save(folder.filePath(file))) stop(QStringLiteral("cannot write ") + file);
      manifest << file << '\t' << name << '\t' << theme << '\t' << scale << '\t' << size << '\t' << picture.width()
               << 'x' << picture.height() << '\t' << (opened ? "yes" : "NO") << '\t'
               << QString::fromStdString(window.active_screen_id()) << '\t' << waited << '\n';
      ++saved;
    };

    for (const QString& theme : o.themes) {
      window.apply_theme(theme.toStdString(), false);
      for (const QString& scale : o.scales) {
        window.set_font_scale(scale.toDouble(), false);
        for (const QString& size : o.sizes) {
          const QStringList wh = size.split(QLatin1Char('x'));
          window.resize(wh[0].toInt(), wh[1].toInt());
          for (const QString& screen : screens) {
            const bool opened = window.navigate_to(screen.toStdString());
            window.dismiss_notification();
            const int waited = settle(&window, o.settle_ms);
            save(&window, screen, theme, scale, size, opened, waited);
          }
          if (o.dialogs) {
            if (QDialog* palette = window.open_command_palette()) {
              const int waited = settle(palette, 120);
              save(palette, QStringLiteral("dialog-command-palette"), theme, scale, size, true, waited);
              palette->close();
            }
            if (QDialog* help = window.open_shortcut_help()) {
              const int waited = settle(help, 120);
              save(help, QStringLiteral("dialog-shortcut-help"), theme, scale, size, true, waited);
              help->close();
            }
            QApplication::processEvents();
          }
        }
      }
    }
  }
  manifest.flush();
  std::error_code ec;
  fs::current_path(fs::temp_directory_path(), ec);
  fs::remove_all(root, ec);
  std::printf("screen_capture: %d pictures in %s\n", saved, qPrintable(folder.path()));
  return 0;
}
