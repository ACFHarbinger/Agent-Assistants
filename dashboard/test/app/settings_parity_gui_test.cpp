// Application Settings against a real window (offscreen): live preview and discard, Update
// persisting, colour and contrast rules, font family, background image (fit, opacity, missing
// file, per theme, never copied), shortcuts, start screen, screen defaults, thumbnail default,
// log level and file, export/import, profiles and relaunch. With SETTINGS_PARITY_SHOTS set to a
// folder it also saves a screenshot of every page and of the window with a background image
// and custom colours.

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QImage>
#include <QLinearGradient>
#include <QLoggingCategory>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTabWidget>
#include <unistd.h>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <string>

#include "support/isolated_settings.hpp"
#include "app/application_settings_dialog.hpp"
#include "app/background_canvas.hpp"
#include "app/command_palette_dialog.hpp"
#include "app/dashboard_logging.hpp"
#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/local_account.hpp"
#include "core/settings_store.hpp"
#include "core/settings_transfer.hpp"
#include "core/theme.hpp"
#include "net/api_client.hpp"
#include "ui/frame/layout_store.hpp"

namespace {

using namespace rp::dashboard;
using Dialog = ApplicationSettingsDialog;

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (cond) {
    std::cout << "ok: " << msg << "\n";
  } else {
    ++g_failures;
    std::cerr << "SETTINGS PARITY GUI FAIL: " << msg << "\n";
  }
}

void pump() {
  for (int i = 0; i < 4; ++i) {
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
}

bool near(QColor a, QColor b, int tolerance = 6) {
  return std::abs(a.red() - b.red()) <= tolerance && std::abs(a.green() - b.green()) <= tolerance &&
         std::abs(a.blue() - b.blue()) <= tolerance;
}

// Share of pixels in `rect` within a small distance of `colour`.
double share_of(const QImage& image, QRect rect, QColor colour) {
  rect = rect.intersected(image.rect());
  if (rect.isEmpty()) return 0;
  long hits = 0;
  long total = 0;
  for (int y = rect.top(); y <= rect.bottom(); y += 3) {
    for (int x = rect.left(); x <= rect.right(); x += 3) {
      ++total;
      if (near(image.pixelColor(x, y), colour)) ++hits;
    }
  }
  return total ? static_cast<double>(hits) / static_cast<double>(total) : 0;
}

// The active screen's rectangle in window coordinates.
QRect content_rect(MainWindow& shell) {
  auto* stack = shell.findChild<QStackedWidget*>();
  QWidget* page = stack ? stack->currentWidget() : nullptr;
  if (!page) return {};
  return QRect(page->mapTo(&shell, QPoint(0, 0)), page->size());
}

QImage grab(QWidget& widget) {
  pump();
  return widget.grab().toImage().convertToFormat(QImage::Format_RGB32);
}

QStringList files_under(const QString& root) {
  QStringList out;
  QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext()) out << it.next();
  out.sort();
  return out;
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const std::filesystem::path root =
      std::filesystem::path("/var/tmp") / ("settings-parity-gui-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root / "data", ec);
  std::filesystem::create_directories(root / "images", ec);
  const auto data_root = root / "data";
  const QString images = QString::fromStdString((root / "images").string());
  const QString shots = qEnvironmentVariable("SETTINGS_PARITY_SHOTS");
  if (!shots.isEmpty()) QDir().mkpath(shots);
  auto shot = [&shots](QWidget& widget, const QString& name) {
    if (shots.isEmpty()) return;
    pump();
    const QString path = shots + "/" + name + ".png";
    check(widget.grab().save(path), ("screenshot " + name).toStdString());
  };

  // Fixtures: a flat magenta image for pixel checks, a flat green one for the per-theme check
  // and a gradient for the screenshots. They stay outside the data root.
  const QColor magenta(255, 0, 255);
  const QColor green(0, 200, 0);
  const QString magenta_png = images + "/magenta.png";
  const QString green_png = images + "/green.png";
  const QString gradient_png = images + "/gradient.png";
  {
    QImage flat(320, 200, QImage::Format_RGB32);
    flat.fill(magenta);
    flat.save(magenta_png);
    flat.fill(green);
    flat.save(green_png);
    QImage gradient(1600, 1000, QImage::Format_RGB32);
    QPainter painter(&gradient);
    QLinearGradient fill(0, 0, 1600, 1000);
    fill.setColorAt(0, QColor("#1d3557"));
    fill.setColorAt(0.5, QColor("#6a4c93"));
    fill.setColorAt(1, QColor("#e76f51"));
    painter.fillRect(gradient.rect(), fill);
    painter.setPen(QPen(QColor(255, 255, 255, 60), 3));
    for (int x = -1000; x < 1600; x += 80) painter.drawLine(x, 0, x + 1000, 1000);
    painter.end();
    gradient.save(gradient_png);
  }

  SettingsStore prefs(SettingsStore::default_path(data_root));
  prefs.load();
  check(bind_account_settings(prefs, LocalAccount{"parity", "Parity"}), "bind the test account");
  ApiClient api(data_root);
  api.set_base_url("http://127.0.0.1:9");
  ServerLauncher launcher(data_root, "127.0.0.1", 9, data_root);
  MainWindow shell(&api, &prefs, &launcher, data_root.string(), data_root.string());
  shell.resize(1440, 900);
  shell.show();
  pump();

  auto choice = Dialog::UnsavedChoice::kDiscard;
  QString picked_file;
  auto open = [&]() -> Dialog* {
    pump();
    Dialog* dialog = shell.open_application_settings();
    if (!dialog) return nullptr;
    dialog->set_unsaved_prompt([&choice] { return choice; });
    dialog->set_confirm([](const QString&) { return true; });
    dialog->set_file_picker([&picked_file](bool, const QString&) { return picked_file; });
    dialog->resize(1100, 820);
    pump();
    return dialog;
  };
  auto stock = [](const char* theme) { return std::string(palette_for(theme).bg); };
  auto sheet_has = [&shell](const std::string& text) {
    return shell.styleSheet().contains(QString::fromStdString(text), Qt::CaseInsensitive);
  };
  const std::string velvet_bg = stock("velvet");
  check(sheet_has(velvet_bg), "the window starts on the default theme");
  shot(shell, "main-window-plain");

  // ---- Preview before Update; Close with Discard reverts -----------------------------------
  {
    Dialog* dialog = open();
    check(dialog && dialog->isVisible(), "settings opens");
    check(dialog->tabs()->count() == 7, "seven pages");
    dialog->set_draft("ui.theme", "parchment");
    check(sheet_has(stock("parchment")) && prefs.value("ui.theme") != "parchment",
          "a theme draft previews on the window without being stored");
    choice = Dialog::UnsavedChoice::kCancel;
    dialog->reject();
    check(dialog->isVisible(), "Cancel keeps the window open with its draft");
    choice = Dialog::UnsavedChoice::kDiscard;
    dialog->reject();
    check(!dialog->isVisible() && sheet_has(velvet_bg) && prefs.value("ui.theme") != "parchment",
          "Discard closes and reverts the preview");
  }

  // ---- Colours: Update persists, the contrast floor refuses unreadable text ----------------
  {
    Dialog* dialog = open();
    dialog->set_draft("ui.colors.velvet.window_bg", "#203040");
    dialog->set_draft("ui.colors.velvet.accent", "#e9c46a");
    check(sheet_has("#203040"), "a colour draft previews");
    check(dialog->update_settings(), "Update saves colours");
    SettingsStore disk(SettingsStore::default_path(data_root));
    disk.load();
    check(bind_account_settings(disk, LocalAccount{"parity", "Parity"}) &&
              disk.value("ui.colors.velvet.window_bg") == "#203040" &&
              disk.value("ui.colors.velvet.accent") == "#e9c46a",
          "colours are on disk after Update");
    dialog->set_draft("ui.colors.velvet.text", "#213141");
    check(!dialog->update_settings() && dialog->notice()->text().contains("hard to read") &&
              prefs.value("ui.colors.velvet.text").empty(),
          "text that cannot be read on the window is refused");
    dialog->set_draft("ui.colors.velvet.text", "");
    check(!dialog->dirty(), "per-colour reset clears the draft");
    // Locked tones: an error colour is not a row and is not overridable.
    check(prefs.definition("ui.colors.velvet.error") == nullptr, "status tones are not editable");
    dialog->set_draft("ui.corner_radius", "0");
    check(dialog->update_settings() && sheet_has("border-radius: 0px"), "corner radius applies");
    dialog->set_draft("ui.corner_radius", "-1");
    dialog->update_settings();

    // Font family: the application font changes, and the system font comes back.
    const QString before = QApplication::font().family();
    QString family;
    for (const QString& candidate : QFontDatabase::families()) {
      if (candidate != before && is_valid_font_family(candidate.toStdString())) {
        family = candidate;
        break;
      }
    }
    if (family.isEmpty()) {
      std::cout << "skip: no second font family on this machine\n";
    } else {
      dialog->set_draft("ui.font_family", family.toStdString());
      dialog->update_settings();
      check(QApplication::font().families().value(0) == family, "the font family applies");
      dialog->set_draft("ui.font_family", "");
      dialog->update_settings();
      check(QApplication::font().family() == before, "clearing the family restores the font");
    }
    dialog->reject();
  }

  // ---- Background image ----------------------------------------------------------------------
  const QStringList data_files_before = files_under(QString::fromStdString(data_root.string()));
  {
    Dialog* dialog = open();
    BackgroundCanvas* canvas = shell.background_canvas();
    check(canvas != nullptr, "the window has a background canvas");
    dialog->set_draft("ui.background.enabled", "true");
    dialog->set_draft("ui.background.path", magenta_png.toStdString());
    dialog->set_draft("ui.background.dim", "0");
    check(dialog->update_settings() && canvas->image_active(), "the background image loads");
    const QRect content = content_rect(shell);
    const double fill_share = share_of(grab(shell), content, magenta);
    if (auto* sidebar = shell.findChild<QWidget*>("navSidebar")) {
      const QRect area(sidebar->mapTo(&shell, QPoint(0, 0)), sidebar->size());
      check(share_of(grab(shell), area, magenta) < 0.02, "the sidebar keeps its own fill");
    }
    check(fill_share > 0.05, "the image shows inside the screen content (" +
                                 std::to_string(fill_share) + ")");
    dialog->set_draft("ui.background.fit", "center");
    dialog->update_settings();
    const double center_share = share_of(grab(shell), content, magenta);
    check(center_share < fill_share && center_share > 0, "Centre shows less than Fill");
    for (const char* fit : {"fit", "stretch", "tile"}) {
      dialog->set_draft("ui.background.fit", fit);
      dialog->update_settings();
      check(canvas->image_active() && share_of(grab(shell), content, magenta) > 0,
            std::string("fit mode ") + fit + " paints the image");
    }
    dialog->set_draft("ui.background.fit", "fill");
    dialog->set_draft("ui.background.opacity", "40");
    dialog->update_settings();
    check(share_of(grab(shell), content, magenta) < 0.01, "lower opacity blends the image");
    dialog->set_draft("ui.background.opacity", "100");
    dialog->update_settings();

    // Overlays stay solid over the image.
    shell.push_notification({NotificationSeverity::Success, "parity", "Saved", "detail", "jobs"});
    pump();
    if (auto* toast = shell.findChild<QWidget*>("toastOverlay"); toast && toast->isVisible()) {
      const QRect area(toast->mapTo(&shell, QPoint(0, 0)), toast->size());
      check(share_of(grab(shell), area.adjusted(4, 4, -4, -4), magenta) < 0.05,
            "the toast is not see-through");
      shot(shell, "overlay-toast");
    }
    shell.dismiss_notification();
    if (auto* palette = shell.open_command_palette()) {
      pump();
      check(share_of(grab(*palette), palette->rect().adjusted(4, 4, -4, -4), magenta) < 0.05,
            "the command palette is not see-through");
      shot(*palette, "overlay-command-palette");
      palette->close();
    }
    if (auto* help = shell.open_shortcut_help()) {
      pump();
      check(share_of(grab(*help), help->rect().adjusted(4, 4, -4, -4), magenta) < 0.05,
            "shortcut help is not see-through");
      help->close();
    }

    // A missing file: plain colour, one notice, the stored path left alone.
    const QString missing = images + "/missing.png";
    dialog->set_draft("ui.background.path", missing.toStdString());
    dialog->update_settings();
    check(!canvas->image_active() && !shell.background_notice().isEmpty() &&
              prefs.value("ui.background.path") == missing.toStdString() &&
              share_of(grab(shell), content, magenta) == 0,
          "a missing image falls back to the plain colour with a notice");

    // Per theme.
    dialog->set_draft("ui.background.per_theme", "true");
    dialog->set_draft("ui.background.velvet.path", magenta_png.toStdString());
    dialog->set_draft("ui.background.velvet.dim", "0");
    dialog->set_draft("ui.background.parchment.path", green_png.toStdString());
    dialog->set_draft("ui.background.parchment.dim", "0");
    dialog->update_settings();
    check(canvas->image_path() == magenta_png && shell.background_notice().isEmpty(),
          "per-theme image for velvet, and the missing-file notice is gone");
    dialog->set_draft("ui.theme", "parchment");
    dialog->update_settings();
    check(canvas->image_path() == green_png && share_of(grab(shell), content, green) > 0.05,
          "switching theme switches the image");
    dialog->set_draft("ui.theme", "velvet");
    dialog->update_settings();
    dialog->reject();
  }
  check(files_under(QString::fromStdString(data_root.string())).filter(".png").isEmpty() &&
            files_under(QString::fromStdString(data_root.string())).filter(".png") ==
                data_files_before.filter(".png"),
        "no image is copied into the data root");

  // ---- Shortcuts ------------------------------------------------------------------------------
  {
    Dialog* dialog = open();
    dialog->set_draft("ui.shortcuts.global.command_palette", "Ctrl+J");
    check(dialog->update_settings() &&
              shell.shortcut_keys("global.command_palette") ==
                  QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+J"))},
          "a rebound shortcut takes effect");
    dialog->set_draft("ui.shortcuts.global.settings", "Ctrl+J");
    check(!dialog->update_settings() && dialog->notice()->text().contains("share a shortcut"),
          "a clashing shortcut is refused");
    dialog->set_draft("ui.shortcuts.global.settings", "");
    dialog->set_draft("ui.shortcuts.global.command_palette", "none");
    check(dialog->update_settings() && shell.shortcut_keys("global.command_palette").isEmpty(),
          "\"none\" unbinds a shortcut");
    dialog->set_draft("ui.shortcuts.global.command_palette", "");
    dialog->update_settings();
    check(shell.shortcut_keys("global.command_palette") ==
              QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+K"))},
          "reset restores the stock key");
    dialog->reject();
  }

  // ---- Screen defaults, thumbnail size, log level ---------------------------------------------
  {
    Dialog* dialog = open();
    dialog->set_draft("screen_defaults.tasks.status", "done");
    dialog->set_draft("ui.thumbnail_px", "256");
    dialog->set_draft("logging.level", "error");
    check(dialog->update_settings(), "Update saves screen defaults");
    check(common::LayoutStore::preference_default("ui.thumbnail_px").value_or("") == "256",
          "Review sees the default thumbnail size");
    check(!QLoggingCategory("parity.check").isWarningEnabled(), "log level error hides warnings");
    dialog->set_draft("logging.level", "default");
    dialog->update_settings();
    check(QLoggingCategory("parity.check").isWarningEnabled(), "log level default shows warnings");
    dialog->reject();
    shell.navigate_to("tasks");
    pump();
    QComboBox* status = nullptr;
    if (auto* stack = shell.findChild<QStackedWidget*>(); stack && stack->currentWidget()) {
      for (auto* combo : stack->currentWidget()->findChildren<QComboBox*>()) {
        if (combo->findData("in_progress") >= 0) status = combo;
      }
    }
    check(status && status->currentData().toString() == "done",
          "Tasks opens on the default status when it has none saved");
    shell.navigate_to("overview");
  }

  // ---- Export, import (staged as a draft), profiles -------------------------------------------
  {
    Dialog* dialog = open();
    const QString exported = images + "/export.json";
    check(dialog->export_to(exported) && QFile(exported).size() > 0, "export writes a file");
    QFile file(exported);
    check(file.open(QIODevice::ReadOnly), "the export reads back");
    const QString text = QString::fromUtf8(file.readAll());
    check(text.contains("ui.colors.velvet.window_bg") && !text.contains("logging.") &&
              !text.contains("server"),
          "export holds appearance rows and leaves device and server rows out");
    const QString other = images + "/other.json";
    {
      QFile out(other);
      check(out.open(QIODevice::WriteOnly), "write an import fixture");
      out.write(QByteArray::fromStdString(settings_file_json({{"ui.accent", "#ff8800"}}, "t")));
    }
    check(dialog->import_from(other) && dialog->draft("ui.accent") == "#ff8800" &&
              prefs.value("ui.accent") != "#ff8800" && sheet_has("#ff8800"),
          "import stages a draft and previews it");
    choice = Dialog::UnsavedChoice::kDiscard;
    dialog->reject();
    check(prefs.value("ui.accent") != "#ff8800" && !sheet_has("#ff8800"),
          "discarding an import leaves settings as they were");
    dialog = open();
    check(dialog->import_from(exported) && !dialog->dirty(),
          "importing the export reproduces the saved settings");
    check(dialog->save_profile("work") && dialog->profile_names().contains("work"),
          "save a profile");
    check(std::filesystem::exists(dialog->profiles_dir() / "work.json") &&
              dialog->profiles_dir().string().find(data_root.string()) == 0,
          "profiles live under the data root, per account");
    check(dialog->delete_profile("work") && !dialog->profile_names().contains("work"),
          "delete a profile");
    dialog->reject();
  }

  // ---- Log file ----------------------------------------------------------------------------------
  {
    const auto dir = dashboard_logging::log_dir(data_root);
    dashboard_logging::install_message_handler();
    check(dashboard_logging::open_log_file(dir), "the log file opens");
    qWarning("settings parity log line");
    dashboard_logging::close_log_file();
    QFile log(QString::fromStdString((dir / "dashboard.log").string()));
    check(log.open(QIODevice::ReadOnly) && log.readAll().contains("settings parity log line"),
          "a log line reaches the file");
    check(dashboard_logging::clear_logs(data_root) >= 1, "log files can be deleted");
  }

  // ---- Start screen, in a second window ---------------------------------------------------------
  {
    Dialog* dialog = open();
    dialog->set_draft("ui.startup_screen", "jobs");
    dialog->set_draft("ui.restore_last_screen", "false");
    check(dialog->update_settings() && dialog->relaunch_needed(),
          "start screen saves and asks for a relaunch");
    dialog->reject();
    {
      MainWindow second(&api, &prefs, &launcher, data_root.string(), data_root.string());
      check(second.active_screen_id() == "jobs", "a new window opens on the start screen");
      second.show();
      second.request_relaunch();
      check(qApp->property("dashboardRelaunch").toBool() && !second.isVisible(),
            "Relaunch closes the window and marks the relaunch for main()");
      qApp->setProperty("dashboardRelaunch", false);
    }
    check(common::LayoutStore::preference_default("ui.thumbnail_px").value_or("") == "256",
          "the first window keeps its screen defaults after another window closes");
    dialog = open();
    dialog->set_draft("ui.startup_screen", "");
    dialog->set_draft("ui.restore_last_screen", "true");
    dialog->update_settings();
    dialog->reject();
  }

  // ---- Screenshots ---------------------------------------------------------------------------------
  if (!shots.isEmpty()) {
    Dialog* dialog = open();
    dialog->set_draft("ui.background.per_theme", "false");
    dialog->set_draft("ui.background.path", gradient_png.toStdString());
    dialog->set_draft("ui.background.dim", "35");
    dialog->set_draft("ui.background.surface_opacity", "88");
    dialog->set_draft("ui.colors.velvet.sidebar_bg", "#1a2233");
    dialog->set_draft("ui.colors.velvet.button_bg", "#2a3a55");
    dialog->update_settings();
    shell.navigate_to("tasks");
    shot(shell, "main-window-background-custom-colours");
    shell.navigate_to("overview");
    shot(shell, "main-window-overview-background");
    const QStringList names = {"1-startup-profiles", "2-screen-defaults", "3-display-media",
                               "4-appearance",      "5-system-logging",  "6-shortcuts",
                               "7-reset"};
    for (int i = 0; i < dialog->tabs()->count(); ++i) {
      dialog->tabs()->setCurrentIndex(i);
      shot(*dialog, "page-" + names.value(i));
      auto* scroll = qobject_cast<QScrollArea*>(dialog->tabs()->widget(i));
      if (scroll && scroll->widget() && scroll->widget()->height() > scroll->viewport()->height()) {
        shot(*scroll->widget(), "page-" + names.value(i) + "-full");
      }
    }
    dialog->reject();
  }

  std::filesystem::remove_all(root, ec);
  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed.\n";
    return 1;
  }
  std::cout << "settings_parity_gui: all checks passed\n";
  return 0;
}
