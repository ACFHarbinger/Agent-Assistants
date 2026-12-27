// Pictures of every screen and of the two shell dialogs, for comparing before and after a
// change to the look. Run by hand; not a test.
//
//   build/debug/screen_capture --out ~/RoguePlay-Data/screenshots/<name>/ui-overhaul --label before
//       [--screens tasks,jobs | none]  [--themes velvet,obsidian,parchment]  [--scales 1.0,2.0]
//       [--densities compact,comfortable,spacious]  [--sizes 1280x800]  [--dialogs]
//       [--desks review,game | every]  [--jobs]  [--atlas]  [--settle-ms 1500]
//
// Without --screens it takes every registered screen; "none" with --dialogs takes the command
// palette and the shortcut help alone. Without --densities it takes Comfortable, and only the
// other two add their name to a picture's file name, so older sets still pair up. --desks adds
// one picture of Overview with each named sidebar desk open (desk-review__...); the screens
// themselves are always taken with every screen listed. The manifest's `sidebar` column is the
// sidebar's place in a picture, for a comparison that leaves it out. --jobs adds the job strip
// with made-up jobs in it (jobs-strip__...), the list it opens (jobs-list__...) and the strip
// with only images waiting for review (jobs-review__...). --atlas fills the Atlas from the
// repository's fixtures and takes its views, tabs, toggles, selections and dialogs (atlas-...__),
// after everything else, so the other pictures are the same with and without it.
//
// The app runs offscreen with no server (the closed port every test program gets), an empty
// data folder and a home of its own, so the pictures show empty states and no project file.
// Areas drawn by the GPU (3D views, web pages, video) come out blank. --out must be outside
// every git checkout. Each run writes <out>/<label>/manifest.tsv: one row per picture with
// what navigate_to() answered, so a refused screen is not read as the screen.
//
// A picture is taken once the screen is at rest: no status strip says Loading, every request
// has been answered, and three grabs in a row are the same. A screen that never rests (a
// pulsing dot) is taken after --settle-ms, and the manifest's `moving` column says where it
// moved, so `just harness::shots-diff` leaves that area out. Two runs of one build then give the same
// pictures, but for a screen that prints the time (Agents > Overview's "Updated 19:22:10").
//
// Asked for more than one look (theme, density, text scale, size), it runs itself once for
// each: a window keeps what one look did to it, and the next look's pictures would show it.
//
// A screen that asks the theme for a size by a misspelt name gets 0, which a picture shows as
// a missing gap at best. Every such name is printed at the end and the run exits 1.
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QNetworkReply>
#include <QPixmap>
#include <QRegularExpression>
#include <QTextStream>
#include <QTimer>

#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/file.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/command_palette_dialog.hpp"
#include "app/job_list_panel.hpp"
#include "app/main_window.hpp"
#include "app/pipeline_status_strip.hpp"
#include "app/screen_capture_atlas.hpp"
#include "app/screen_capture_looks.hpp"
#include "app/shortcut_help_dialog.hpp"
#include "core/command_palette.hpp"
#include "core/nav_desks.hpp"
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
  QStringList densities{QStringLiteral("comfortable")};
  QStringList sizes{QStringLiteral("1280x800")};
  QStringList desks;  // sidebar desks to take a picture of
  bool dialogs = false;
  bool jobs = false;  // the job strip and its list, with made-up jobs
  bool atlas = false;  // the Atlas, filled from fixtures
  bool one_of_many = false;  // this process takes one look of a run of several
  int settle_ms = 1500;
};

fs::path g_world;  // the throwaway home and data folder, once made

QStringList g_misspelt;  // what theme_px() and theme_gaps() said about a name they do not know
QtMessageHandler g_other_messages = nullptr;

void note_misspelt_sizes(QtMsgType type, const QMessageLogContext& context, const QString& message) {
  if (message.startsWith(QStringLiteral("theme_px:")) || message.startsWith(QStringLiteral("theme_gaps:"))) {
    if (!g_misspelt.contains(message)) g_misspelt << message;
  }
  if (g_other_messages) g_other_messages(type, context, message);
}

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
    bool* flag = a == QStringLiteral("--dialogs") ? &o.dialogs : a == QStringLiteral("--jobs") ? &o.jobs
                 : a == QStringLiteral("--atlas") ? &o.atlas
                 : a == QLatin1String(capture::kOneOfMany) ? &o.one_of_many : nullptr;
    if (flag) {
      *flag = true;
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
    else if (a == QStringLiteral("--densities")) o.densities = list;
    else if (a == QStringLiteral("--sizes")) o.sizes = list;
    else if (a == QStringLiteral("--desks")) o.desks = list;
    else if (a == QStringLiteral("--settle-ms")) o.settle_ms = value.toInt();
    else stop(QStringLiteral("unknown option ") + a);
  }
  static const QRegularExpression size(QStringLiteral("^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$"));
  for (const QString& s : o.sizes) {
    if (!size.match(s).hasMatch()) stop(QStringLiteral("a size is written 1280x800, not ") + s);
  }
  if (o.desks == QStringList{QStringLiteral("every")}) {
    o.desks.clear();
    for (const NavDesk& desk : nav_desks()) o.desks << QString::fromStdString(desk.id);
  }
  for (const QString& d : o.desks) {
    if (d == QLatin1String(kAllDesk) || !is_desk_id(d.toStdString())) stop(QStringLiteral("no desk is named ") + d);
  }
  for (const QString& d : o.densities) {
    // parse_density() reads an unknown word as Comfortable; a typo must not pass as one.
    if (density_id(parse_density(d.toStdString())) != d.toStdString()) {
      stop(QStringLiteral("a density is compact, comfortable or spacious, not ") + d);
    }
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

// The box around the pixels that differ; empty when the pictures are the same.
QRect difference(const QImage& a, const QImage& b) {
  if (a.size() != b.size()) return a.rect() | b.rect();
  int left = a.width(), right = -1, top = -1, bottom = -1;
  for (int y = 0; y < a.height(); ++y) {
    const auto* row_a = reinterpret_cast<const QRgb*>(a.constScanLine(y));
    const auto* row_b = reinterpret_cast<const QRgb*>(b.constScanLine(y));
    if (std::equal(row_a, row_a + a.width(), row_b)) continue;
    if (top < 0) top = y;
    bottom = y;
    for (int x = 0; x < a.width(); ++x) {
      if (row_a[x] != row_b[x]) {
        left = std::min(left, x);
        right = std::max(right, x);
      }
    }
  }
  return top < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

// A status strip says Loading, or a request has not been answered yet.
bool busy(const std::vector<const QObject*>& owners) {
  for (const QObject* owner : owners) {
    for (const auto* strip : owner->findChildren<common::ScreenStatusStrip*>()) {
      if (strip->state() == common::ScreenStatusStrip::State::Loading) return true;
    }
    for (const auto* reply : owner->findChildren<QNetworkReply*>()) {
      if (reply->isRunning()) return true;
    }
  }
  return false;
}

void pump(int ms) {
  QElapsedTimer clock;
  clock.start();
  while (clock.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10);
}

struct Rested {
  QImage picture;
  int waited_ms = 0;
  QRect moving;  // where it was still changing when the wait ran out
};

long area(const QRect& r) { return static_cast<long>(r.width()) * r.height(); }

// Waits for `what` to come to rest and returns the picture of it. A screen starts its requests
// up to 200 ms after it opens, so nothing is judged before that. At rest means three grabs in a
// row are the same: together they span more than one tick of the animations in the app (120 ms).
//
// A screen with an animation never rests. Once `limit_ms` has passed it is taken at the next
// grab where only the animation moved: a change no larger than four times the smallest seen,
// which leaves out a page that reloads itself (Command Telemetry, every 2 s). A second later
// it is taken whatever it shows, and the whole of what moved is recorded.
Rested rest(QWidget* what, const std::vector<const QObject*>& owners, int limit_ms) {
  QElapsedTimer clock;
  clock.start();
  pump(220);
  QImage last = what->grab().toImage().convertToFormat(QImage::Format_RGB32);
  std::vector<QRect> changes;
  int quiet = 0;
  for (;;) {
    pump(110);
    QImage now = what->grab().toImage().convertToFormat(QImage::Format_RGB32);
    const QRect changed = difference(last, now);
    changes.push_back(changed);
    last = std::move(now);
    const bool idle = !busy(owners);
    quiet = changed.isEmpty() && idle ? quiet + 1 : 0;
    const int waited = static_cast<int>(clock.elapsed());
    if (quiet >= 2) return {last, waited, QRect()};
    if (waited < limit_ms) continue;

    const size_t from = changes.size() > 8 ? changes.size() - 8 : 0;
    long smallest = 0;
    for (size_t i = from; i < changes.size(); ++i) {
      if (!changes[i].isEmpty() && (smallest == 0 || area(changes[i]) < smallest)) smallest = area(changes[i]);
    }
    const auto steady = [smallest](const QRect& r) { return r.isEmpty() || area(r) <= 4 * smallest; };
    const bool give_up = waited >= limit_ms + 1000;
    if (!give_up && !(idle && steady(changed))) continue;
    QRect moving;
    for (size_t i = from; i < changes.size(); ++i) {
      if (give_up || steady(changes[i])) moving |= changes[i];
    }
    return {last, waited, moving};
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
  const QDir folder(QDir(o.out).filePath(o.label));
  const capture::Looks looks{o.themes, o.densities, o.scales, o.sizes};
  if (looks.count() > 1) return capture::one_process_per_look(arguments, folder, looks);
  const fs::path root = empty_world();
  use_fixed_closed_port();
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  QApplication::setCursorFlashTime(0);  // a blinking caret would make two runs differ
  g_other_messages = qInstallMessageHandler(note_misspelt_sizes);
  if (!folder.mkpath(QStringLiteral("."))) stop(QStringLiteral("cannot create ") + folder.path());
  QFile manifest_file(folder.filePath(QStringLiteral("manifest.tsv")));
  const auto how = o.one_of_many ? QIODevice::Append : QIODevice::WriteOnly;
  if (!manifest_file.open(how | QIODevice::Text)) stop(QStringLiteral("cannot write the manifest"));
  QTextStream manifest(&manifest_file);
  if (!o.one_of_many) manifest << capture::kManifestHeader;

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

    const std::vector<const QObject*> owners{&window, &api};
    QString theme, density, scale, size;  // the look of the pictures being taken
    const auto save = [&](QWidget* what, const QString& name, bool opened) {
      const Rested rested = rest(what, owners, o.settle_ms);
      const QString suffix = density == QStringLiteral("comfortable") ? QString() : QStringLiteral("__") + density;
      const QString file = QStringLiteral("%1__%2__%3__s%4%5.png")
                               .arg(QString(name).replace(QLatin1Char('/'), QLatin1Char('_')), theme, size)
                               .arg(qRound(scale.toDouble() * 100))
                               .arg(suffix);
      if (!rested.picture.save(folder.filePath(file))) stop(QStringLiteral("cannot write ") + file);
      const QRect m = rested.moving;
      const QWidget* bar = window.sidebar_widget();
      const QRect side = what == &window && bar->isVisible() ? QRect(bar->mapTo(&window, QPoint(0, 0)), bar->size())
                                                             : QRect();
      const auto place = [](const QRect& r) {
        return r.isEmpty() ? QStringLiteral("-")
                           : QStringLiteral("%1,%2,%3,%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
      };
      manifest << file << '\t' << name << '\t' << theme << '\t' << density << '\t' << scale << '\t' << size << '\t'
               << rested.picture.width() << 'x' << rested.picture.height() << '\t' << (opened ? "yes" : "NO") << '\t'
               << QString::fromStdString(window.active_screen_id()) << '\t' << rested.waited_ms << '\t' << place(m)
               << '\t' << place(side) << '\n';
      ++saved;
    };

    // Puts the window in every look that was asked for, one after the other.
    const auto each_look = [&](const std::function<void()>& take) {
      for (const QString& a_theme : o.themes) {
        theme = a_theme;
        window.apply_theme(theme.toStdString(), false);
        for (const QString& a_density : o.densities) {
          density = a_density;
          ThemeOptions with = window.current_theme_options();
          with.density = parse_density(density.toStdString());
          window.apply_theme_options(with, false);
          for (const QString& a_scale : o.scales) {
            scale = a_scale;
            window.set_font_scale(scale.toDouble(), false);
            for (const QString& a_size : o.sizes) {
              size = a_size;
              const QStringList wh = size.split(QLatin1Char('x'));
              window.resize(wh[0].toInt(), wh[1].toInt());
              take();
            }
          }
        }
      }
    };
    each_look([&] {
      for (const QString& screen : screens) {
        const bool opened = window.navigate_to(screen.toStdString());
        window.dismiss_notification();
        save(&window, screen, opened);
      }
      if (o.dialogs) {
        if (QDialog* palette = window.open_command_palette()) {
          save(palette, QStringLiteral("dialog-command-palette"), true);
          palette->close();
        }
        if (QDialog* help = window.open_shortcut_help()) {
          save(help, QStringLiteral("dialog-shortcut-help"), true);
          help->close();
        }
        QApplication::processEvents();
      }
      // After the dialogs, which are taken on the last screen of the list as they always were.
      for (const QString& desk : o.desks) {
        const bool opened = window.navigate_to("overview");
        window.set_nav_desk(desk.toStdString());
        save(&window, QStringLiteral("desk-") + desk, opened);
      }
      if (!o.desks.isEmpty()) window.set_nav_desk(kAllDesk);
      if (o.jobs) {
        // No server answers here, so what is put in the strip stays until it is taken out.
        const bool opened = window.navigate_to("overview");
        PipelineStatusStrip* strip = window.pipeline_strip();
        strip->apply_pipeline_jobs_json(R"({"jobs":[
          {"id":"a1","kind":"extract","state":"running","progress":0.42,"status_text":"frame 42/100"},
          {"id":"a2","kind":"train","state":"running","progress":0.08,"status_text":"epoch 1 of 12"},
          {"id":"a3","kind":"stitch","state":"queued"}]})");
        strip->apply_workbench_runs_json(
            R"({"runs":[{"id":"b1","name":"night sweep","status":"waiting_gpu"}]})");
        strip->apply_generation_jobs_json(
            R"({"jobs":[{"id":"c1","status":"pending"},{"id":"c2","status":"pending"},
                        {"id":"c3","status":"pending"}]})");
        save(&window, QStringLiteral("jobs-strip"), opened);
        strip->show_list();
        save(strip->list_panel(), QStringLiteral("jobs-list"), opened);
        strip->list_panel()->close();
        // Nothing going, three images waiting: the strip's line is the review queue.
        strip->apply_pipeline_jobs_json("{}");
        strip->apply_workbench_runs_json("{}");
        save(&window, QStringLiteral("jobs-review"), opened);
        strip->apply_generation_jobs_json("{}");
        QApplication::processEvents();
      }
    });
    if (o.atlas) {
      capture::AtlasPictures atlas(
          window, [&](QWidget* what, const QString& name) { save(what, name, true); },
          [&] {
            for (int waited = 0; busy(owners) && waited < 5000; waited += 20) pump(20);
          },
          QString::fromStdString((root / "repo").string()));
      QString why;
      if (!atlas.load(&why)) stop(QStringLiteral("--atlas: ") + why);
      each_look([&] { atlas.unselected(); });
      each_look([&] { atlas.selected(unblock); });
      for (const QString& name : atlas.missing()) g_misspelt << QStringLiteral("--atlas: no picture of ") + name;
      g_misspelt.removeDuplicates();
    }
  }
  manifest.flush();
  std::error_code ec;
  fs::current_path(fs::temp_directory_path(), ec);
  fs::remove_all(root, ec);
  std::printf("screen_capture: %d pictures in %s\n", saved, qPrintable(folder.path()));
  for (const QString& line : g_misspelt) std::fprintf(stderr, "screen_capture: %s\n", qPrintable(line));
  return g_misspelt.isEmpty() ? 0 : 1;
}
