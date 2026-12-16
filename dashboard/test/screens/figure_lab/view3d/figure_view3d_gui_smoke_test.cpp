// Offscreen smoke test of FigureView3D on a synthetic mannequin (built here, no real
// character). Saves ~/RoguePlay-Data/screenshots/figure-lab/view3d-smoke.png: front, side and
// three-quarter views with +10 % hips over the ghost.

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>

#include <cmath>
#include <iostream>
#include <string>

#include "screens/figure_lab/view3d/figure_view3d.hpp"
#include "support/isolated_settings.hpp"
#include "synthetic_figure.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

void wait_ms(int ms) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10);
}

const MeshBandReading& at(const MeshBandReadings& r, Band b) { return r[static_cast<std::size_t>(b)]; }

int count_colour_near(const QImage& img, QRgb colour, int tol) {
  int n = 0;
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const QRgb c = img.pixel(x, y);
      if (std::abs(qRed(c) - qRed(colour)) <= tol && std::abs(qGreen(c) - qGreen(colour)) <= tol &&
          std::abs(qBlue(c) - qBlue(colour)) <= tol) {
        ++n;
      }
    }
  }
  return n;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  FigureView3D view;
  int measurements = 0, models = 0;
  QObject::connect(&view, &FigureView3D::measurementsChanged, [&] { ++measurements; });
  QObject::connect(&view, &FigureView3D::modelChanged, [&] { ++models; });

  // Before a model: a placeholder, no crash.
  expect(!view.hasModel(), "no model at start");
  expect(!view.renderImage(QSize(200, 300)).isNull(), "renders a placeholder without a model");

  // A bad file is refused with a reason.
  expect(!view.setGlbBytes(QByteArray("not a glb")), "garbage bytes are refused");
  expect(!view.lastError().isEmpty(), "and the error says why");

  const auto glb = figlab_test::make_glb(figlab_test::mannequin());
  const QByteArray bytes(reinterpret_cast<const char*>(glb.data()), static_cast<int>(glb.size()));
  const bool loaded = view.setGlbBytes(bytes, QStringLiteral("probe-b (synthetic)"));
  expect(loaded, "the synthetic GLB loads: " + view.lastError().toStdString());
  expect(view.hasModel() && models == 1, "modelChanged once");
  expect(near(view.originalMesh().height, 1.7, 1e-4), "mannequin is 1.7 units high");

  CardTargets card;
  card.id = "probe-b";
  card.height_cm = 170.0;
  card.height_class = "average";
  card.build = "slim";
  card.bust_grade = "medium";
  view.setTargets(card);
  view.setPlacedBands(true, true, true);
  view.flush();
  const FigureReadings& r0 = view.readings();
  expect(r0.scale.basis == ScaleBasis::ModelMetres, "a 1.7 m model with a 170 cm card is in metres");
  expect(at(r0.original, Band::Waist).spans == 3, "the arms are beside the waist: 3 spans");
  expect(at(r0.original, Band::Waist).m.confidence == Confidence::Low, "arms in the waist slice: low");
  expect(at(r0.original, Band::Bust).target == "medium", "bust target is the card grade");
  expect(at(r0.original, Band::Hips).target == "no target", "hips have no target");
  const double waist0 = at(r0.original, Band::Waist).m.width_units;
  expect(near(waist0, 0.26, 2e-3), "waist is the torso alone (" + std::to_string(waist0) + ")");
  const double hips0 = at(r0.original, Band::Hips).m.width_units;

  // Throttle: ten slider ticks in a row give one recompute.
  measurements = 0;
  for (int i = 1; i <= 10; ++i) {
    FigureProfile p;
    p.band(Band::Hips).width = 1.0 + i * 0.01;
    view.setProfile(p);
  }
  wait_ms(150);
  expect(measurements == 1, "ten quick profile changes recompute once (got " + std::to_string(measurements) + ")");
  const double hips1 = at(view.readings().adjusted, Band::Hips).m.width_units;
  expect(near(hips1, hips0 * 1.10, 3e-3), "adjusted hips +10 % (" + std::to_string(hips1) + " vs " +
                                              std::to_string(hips0 * 1.10) + ")");
  expect(near(at(view.readings().original, Band::Hips).m.width_units, hips0, 1e-9), "the original reading stays");

  // Frozen ruler: while editing, a new card height does not move the scale.
  view.setEditing(true);
  CardTargets other = card;
  other.height_cm = 150.0;
  view.setTargets(other);
  view.flush();
  expect(view.readings().scale.basis == ScaleBasis::ModelMetres, "editing: the ruler stays frozen");
  view.setEditing(false);
  view.flush();
  expect(view.readings().scale.basis == ScaleBasis::CardHeight, "after the edit the new card height applies");
  view.setTargets(card);

  // Pictures: each view renders, the figure is drawn, the ghost shows where it differs.
  FigureProfile wide;
  wide.band(Band::Hips).width = 1.10;
  view.setProfile(wide);
  view.setGhost(true, 0.35);
  view.setOverlay(true);
  const QSize sz(520, 720);
  QElapsedTimer timer;
  timer.start();
  const QImage front = view.renderImage(sz, FigureView::Front);
  const qint64 front_ms = timer.elapsed();
  const QImage side = view.renderImage(sz, FigureView::Side);
  const QImage three = view.renderImage(sz, FigureView::ThreeQuarterLeft);
  const QImage back = view.renderImage(sz, FigureView::Back);
  for (const QImage* img : {&front, &side, &three, &back}) {
    expect(img->size() == sz, "picture has the asked size");
  }
  std::cout << "front render (mannequin, " << view.originalMesh().triangle_count() << " triangles): " << front_ms
            << " ms\n";
  const RenderOptions defaults;
  const QRgb bg = defaults.background;
  // The torso centre (floor centre x, waist height) is figure, not background.
  view.setOverlay(false);
  const QImage plain = view.renderImage(sz, FigureView::Front);
  const RasterFrame frame = fit_frame(sz.width(), sz.height(), view.originalMesh(), 0.0);
  const QRgb centre = plain.pixel(static_cast<int>(frame.floor_x), static_cast<int>(frame.screen_y(0.62 * 1.7)));
  expect((centre & 0xffffffu) != (bg & 0xffffffu), "the torso is drawn at the centre");
  const int ghost_px = count_colour_near(plain, defaults.ghost_colour, 40);
  expect(ghost_px > 50, "the ghost outline is visible (" + std::to_string(ghost_px) + " px)");
  view.setGhost(false);
  const QImage no_ghost = view.renderImage(sz, FigureView::Front);
  expect(count_colour_near(no_ghost, defaults.ghost_colour, 40) < ghost_px / 4, "ghost off removes it");
  view.setGhost(true, 0.35);
  view.setOverlay(true);
  expect(view.millimetresPerPixel().has_value(), "pixel budget known with a scale");
  std::cout << "1 px = " << view.millimetresPerPixel().value_or(-1) << " mm\n";

  // The ghost follows the frame when the overlay is toggled (the label column moves the
  // origin): front with overlay, then without, equals a fresh view drawn without it.
  {
    view.setOverlay(true);
    (void)view.renderImage(sz, FigureView::Front);
    view.setOverlay(false);
    const QImage toggled = view.renderImage(sz, FigureView::Front);
    FigureView3D fresh;
    const bool fresh_loaded = fresh.setGlbBytes(bytes, QStringLiteral("probe-b (synthetic)"));
    expect(fresh_loaded, "fresh view loads");
    fresh.setTargets(card);
    fresh.setPlacedBands(true, true, true);
    fresh.setProfile(wide);
    fresh.setGhost(true, 0.35);
    fresh.setOverlay(false);
    const QImage reference = fresh.renderImage(sz, FigureView::Front);
    expect(toggled == reference, "after an overlay toggle the ghost matches a fresh render pixel for pixel");
    view.setOverlay(true);
  }

  // The widget itself paints offscreen.
  view.resize(sz);
  view.show();
  wait_ms(100);
  const QImage grabbed = view.grab().toImage();
  expect(!grabbed.isNull() && grabbed.width() == sz.width(), "the widget paints");

  // Turntable turns, and stops back on the chosen view.
  view.setView(FigureView::Side);
  view.setTurntable(true);
  wait_ms(300);
  expect(std::abs(view.yawDegrees() - 90.0) > 1.0, "the turntable turns");
  view.setTurntable(false);
  expect(near(view.yawDegrees(), 90.0, 1e-9), "turntable off returns to the view");
  view.setView(FigureView::Front);

  // Screenshot sheet.
  QImage sheet(sz.width() * 3, sz.height(), QImage::Format_ARGB32);
  sheet.fill(Qt::black);
  {
    QPainter p(&sheet);
    p.drawImage(0, 0, front);
    p.drawImage(sz.width(), 0, side);
    p.drawImage(sz.width() * 2, 0, three);
  }
  const QString dir = QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/figure-lab");
  QDir().mkpath(dir);
  const QString out = dir + QStringLiteral("/view3d-smoke.png");
  expect(sheet.save(out), "screenshot saved");
  std::cout << "saved " << out.toStdString() << " (" << sheet.width() << "x" << sheet.height() << ")\n";

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_view3d_gui_smoke: all passed\n";
  return 0;
}
