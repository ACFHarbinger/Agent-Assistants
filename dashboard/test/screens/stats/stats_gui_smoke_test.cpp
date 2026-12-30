// Offscreen GUI smoke for the native Stats screen (#230) & Colour Study (#648).

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <algorithm>
#include <clocale>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "core/theme.hpp"
#include "screens/stats/register.hpp"
#include "screens/stats/stats_screen.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  auto screen = rp::dashboard::stats::create_stats_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };

  check(screen->descriptor().id == "stats", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* widget = static_cast<rp::dashboard::stats::StatsWidget*>(screen->widget());
  check(widget->styleSheet().isEmpty(), "no inline stylesheet on StatsWidget");
  check(widget->tabs() && widget->tabs()->count() == 2, "Colour Study + Telemetry tabs");

  // Telemetry model round-trip (#230 preserved)
  rp::dashboard::stats::StatsReport r;
  r.runs = 2;
  r.wins = 2;
  r.win_rate = 1.0;
  r.fights = 9;
  r.events = 30;
  r.source = "smoke";
  r.cards.push_back({"strike", 3});
  widget->set_report(r);
  check(widget->report().runs == 2, "model round-trip");

  // Colour Study HITL flow (#648)
  auto* study = widget->colour_study();
  check(study != nullptr, "colour study panel exists");
  check(!study->session().is_locked(), "starts blind/unlocked");
  check(!study->session().revealed_targets().has_value(), "targets hidden on startup");
  check(study->lock_button()->isEnabled(), "lock button enabled while blind");

  // Verify no child label leaks target hex before lock
  const auto& pack0 = rp::dashboard::stats::builtin_colour_study_packs().front();
  const auto all_labels = study->findChildren<QLabel*>();
  for (const auto& sw : pack0.swatches) {
    const QString target_hex =
        QString::fromStdString(rp::dashboard::stats::format_hex(sw.color));
    for (const QLabel* lbl : all_labels) {
      check(!lbl->text().contains(target_hex, Qt::CaseInsensitive),
            "target hex never leaked in UI before lock");
    }
  }

  // Mix swatches manually via HSV & RGB controls across slots
  study->select_slot(0);
  study->set_active_rgb(48, 32, 60);
  check(study->session().user_swatches()[0] == (rp::dashboard::stats::RgbColor{48, 32, 60}),
        "RGB control updates user swatch");

  study->select_slot(4);
  study->set_active_hsv(34, 62, 92);
  const auto s4 = study->session().user_swatches()[4];
  check(s4.r > s4.g && s4.g > s4.b, "HSV warm yellow-amber reflected in user swatch");

  // Capture blind state if requested
  const QByteArray shot_dir = qgetenv("RP_STATS_SHOT_DIR");
  auto apply_theme_and_resize = [&](const char* theme_id, int w, int h) {
    rp::dashboard::ThemeOptions opts;
    opts.theme_id = theme_id;
    widget->setProperty("theme_id", QString::fromLatin1(theme_id));
    widget->setProperty(rp::dashboard::ui::kThemeColorsProperty,
                        rp::dashboard::ui::theme_colors_map(opts));
    widget->setProperty(rp::dashboard::ui::kThemeMetricsProperty,
                        rp::dashboard::ui::theme_metrics_map(opts));
    app.setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme(opts)));
    widget->resize(w, h);
    widget->show();
    QApplication::processEvents();
    widget->repaint();
    QApplication::processEvents();
  };

  if (!shot_dir.isEmpty()) {
    QDir().mkpath(QString::fromLocal8Bit(shot_dir));
    apply_theme_and_resize("velvet", 1280, 800);
    widget->grab().save(QString::fromLocal8Bit(shot_dir) +
                        QStringLiteral("/stats_colour_velvet_blind_1280x800.png"));
  }

  // Lock Round 1 and verify reveal + history
  study->select_slot(1);
  study->set_active_rgb(72, 68, 114);
  study->select_slot(2);
  study->set_active_rgb(120, 118, 138);
  study->select_slot(3);
  study->set_active_rgb(96, 136, 102);

  study->lock_study();
  check(study->session().is_locked(), "session locked after Lock Study & Compare");
  check(study->session().revealed_targets().has_value(), "targets revealed after lock");
  check(study->session().evaluation().has_value(), "evaluation revealed after lock");
  check(!study->lock_button()->isEnabled(), "lock button disabled once locked");
  check(study->history_table()->rowCount() == 1, "round 1 added to study history");

  // Round 2: Load a synthetic 5-band QImage (in memory only, blind until locked)
  QImage img(100, 100, QImage::Format_RGB32);
  {
    QPainter p(&img);
    const std::vector<QColor> bands = {
        QColor::fromRgb(28, 34, 52),
        QColor::fromRgb(72, 92, 128),
        QColor::fromRgb(136, 112, 94),
        QColor::fromRgb(196, 152, 98),
        QColor::fromRgb(236, 224, 198),
    };
    for (int i = 0; i < 5; ++i) {
      p.fillRect(0, i * 20, 100, 20, bands[static_cast<size_t>(i)]);
    }
  }
  check(study->load_image_from_qimage(img, QStringLiteral("synthetic_study.png")),
        "load custom QImage");
  check(!study->session().is_locked(), "custom image starts blind");
  check(!study->session().revealed_targets().has_value(), "custom targets hidden before lock");
  check(study->preview_widget()->has_custom_image(), "preview displays custom image");

  // Mix close guesses & lock Round 2 so history shows multiple rounds in screenshots
  study->select_slot(0);
  study->set_active_rgb(34, 40, 62);
  study->select_slot(1);
  study->set_active_rgb(80, 96, 134);
  study->select_slot(2);
  study->set_active_rgb(144, 116, 92);
  study->select_slot(3);
  study->set_active_rgb(204, 158, 96);
  study->select_slot(4);
  study->set_active_rgb(238, 220, 190);
  study->lock_study();
  check(study->history_table()->rowCount() == 2, "round 2 added to study history");

  // Reset into blind round check
  study->reset_round();
  check(!study->session().is_locked(), "reset unlocks for blind round");
  check(!study->session().revealed_targets().has_value(), "reset re-hides targets");
  check(study->history_table()->rowCount() == 2, "reset keeps 2 history rows");

  // Re-lock Round 3 on Velvet Dusk pack with realistic eye bias for visual verification
  study->select_pack(0);
  study->select_slot(0);
  study->set_active_rgb(56, 36, 62);
  study->select_slot(1);
  study->set_active_rgb(88, 74, 118);
  study->select_slot(2);
  study->set_active_rgb(138, 126, 138);
  study->select_slot(3);
  study->set_active_rgb(114, 152, 100);
  study->select_slot(4);
  study->set_active_rgb(248, 192, 92);
  study->lock_study();

  auto median_luma = [](QWidget* target) {
    const QImage shot = target->grab().toImage().convertToFormat(QImage::Format_RGB32);
    std::vector<double> lumas;
    lumas.reserve(static_cast<size_t>((shot.width() / 4 + 1) * (shot.height() / 4 + 1)));
    for (int y = 0; y < shot.height(); y += 4) {
      for (int x = 0; x < shot.width(); x += 4) {
        const QRgb px = shot.pixel(x, y);
        const double l = (0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px)) / 255.0;
        lumas.push_back(l);
      }
    }
    if (lumas.empty()) return 0.0;
    std::nth_element(lumas.begin(), lumas.begin() + lumas.size() / 2, lumas.end());
    return lumas[lumas.size() / 2];
  };

  auto check_geometry = [&](const char* label) {
    check(study->preview_widget()->width() >= 280 && study->preview_widget()->height() >= 200,
          label);
    check(study->swatch_rack()->width() >= 320 && study->swatch_rack()->height() >= 95, label);
    check(study->comparison_widget()->width() >= 340 && study->comparison_widget()->height() >= 220,
          label);
  };

  // Velvet @ 1920x1080 and 1280x800
  apply_theme_and_resize("velvet", 1920, 1080);
  check_geometry("velvet 1920x1080 geometry");
  check(median_luma(widget) < 0.35, "velvet surface is dark");
  if (!shot_dir.isEmpty()) {
    widget->grab().save(QString::fromLocal8Bit(shot_dir) +
                        QStringLiteral("/stats_colour_velvet_1920x1080.png"));
  }

  apply_theme_and_resize("velvet", 1280, 800);
  check_geometry("velvet 1280x800 geometry");
  if (!shot_dir.isEmpty()) {
    widget->grab().save(QString::fromLocal8Bit(shot_dir) +
                        QStringLiteral("/stats_colour_velvet_1280x800.png"));
  }

  // Parchment @ 1920x1080 and 1280x800
  apply_theme_and_resize("parchment", 1920, 1080);
  check_geometry("parchment 1920x1080 geometry");
  check(median_luma(widget) > 0.55, "parchment surface is light");
  if (!shot_dir.isEmpty()) {
    widget->grab().save(QString::fromLocal8Bit(shot_dir) +
                        QStringLiteral("/stats_colour_parchment_1920x1080.png"));
  }

  apply_theme_and_resize("parchment", 1280, 800);
  check_geometry("parchment 1280x800 geometry");
  if (!shot_dir.isEmpty()) {
    widget->grab().save(QString::fromLocal8Bit(shot_dir) +
                        QStringLiteral("/stats_colour_parchment_1280x800.png"));
  }

  if (failures == 0) std::cout << "stats_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
