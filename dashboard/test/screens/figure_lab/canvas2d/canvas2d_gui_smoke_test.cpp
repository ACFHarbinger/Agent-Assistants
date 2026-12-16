// Offscreen GUI smoke test for the Figure Lab 2D canvas (VIZ-STUDIO). It draws a synthetic
// figure with QPainter (transparent background, arms beside the torso at the bust and waist),
// loads it into FigureCanvas2D, places landmarks through the contract JSON, auto-fits the edges
// from alpha, drags the crown line under the frozen ruler, applies a profile and saves a
// screenshot to ~/RoguePlay-Data/screenshots/figure-lab/canvas2d-smoke.png
// (or --screenshots-dir <dir>). Synthetic id "testa" only.

#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRegularExpression>
#include <cmath>
#include <iostream>
#include <string>

#include "screens/figure_lab/canvas2d/canvas2d_warp.hpp"
#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

// The figure: 600 x 1200, centre 300, crown 50, floor 1150 (1100 px tall). Band rows for the
// default fractions: bust 358, waist 468, hips 578; half-widths 100, 70, 105.
constexpr int kW = 600;
constexpr int kH = 1200;
constexpr double kCx = 300;
constexpr double kCrown = 50;
constexpr double kFloor = 1150;

QImage synthetic_figure() {
  QImage img(kW, kH, QImage::Format_ARGB32);
  img.fill(Qt::transparent);
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, false);
  p.setPen(Qt::NoPen);
  const QColor skin(214, 170, 140);
  const QColor cloth(70, 90, 150);
  p.setBrush(skin);
  p.drawEllipse(QPointF(kCx, 120), 55, 70);             // head, top at the crown
  p.drawRect(QRectF(kCx - 22, 185, 44, 90));            // neck
  p.drawRect(QRectF(kCx - 170, 280, 35, 240));          // left arm, beside the torso
  p.drawRect(QRectF(kCx + 135, 280, 35, 240));          // right arm
  QPainterPath torso;
  torso.moveTo(kCx - 110, 270);
  torso.lineTo(kCx - 100, 358);
  torso.lineTo(kCx - 70, 468);
  torso.lineTo(kCx - 105, 578);
  torso.lineTo(kCx - 95, 650);
  torso.lineTo(kCx + 95, 650);
  torso.lineTo(kCx + 105, 578);
  torso.lineTo(kCx + 70, 468);
  torso.lineTo(kCx + 100, 358);
  torso.lineTo(kCx + 110, 270);
  torso.closeSubpath();
  p.setBrush(cloth);
  p.drawPath(torso);
  p.setBrush(QColor(50, 55, 70));
  p.drawRect(QRectF(kCx - 95, 650, 85, kFloor - 650));  // legs
  p.drawRect(QRectF(kCx + 10, 650, 85, kFloor - 650));
  return img;
}

QJsonObject placed_json() {
  return QJsonObject{
      {"id", "testa"},
      {"asset", "concept:base:0:front"},
      {"view", "front"},
      {"frame", QJsonObject{{"centre_x", kCx}, {"floor_y", kFloor}, {"crown_y", kCrown}}},
      {"bands", QJsonObject{{"bust", 0.72}, {"waist", 0.62}, {"hips", 0.52}}},
      {"placed", QJsonArray{"crown", "floor", "centre", "bust", "waist", "hips"}},
      {"updated", "2026-12-16T18:30:00Z"}};
}

void send_mouse(QWidget& w, QEvent::Type type, QPointF pos, Qt::MouseButton button,
                Qt::MouseButtons buttons) {
  QMouseEvent ev(type, pos, w.mapToGlobal(pos), button, buttons, Qt::NoModifier);
  QApplication::sendEvent(&w, &ev);
}

double row_width(const QImage& img, int row, double cx) {
  const QImage argb = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  const AlphaRowFit fit = fit_edges_from_alpha(
      PixelBuffer{reinterpret_cast<const std::uint32_t*>(argb.constBits()), argb.width(),
                  argb.height(), static_cast<int>(argb.bytesPerLine() / 4)},
      row, cx);
  return fit.left && fit.right ? *fit.right - *fit.left : -1.0;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  QString shots = QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/figure-lab");
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--screenshots-dir") shots = QString::fromLocal8Bit(argv[i + 1]);
  }

  FigureCanvas2D canvas;
  canvas.resize(560, 900);
  int landmark_signals = 0;
  int measurement_signals = 0;
  QObject::connect(&canvas, &FigureCanvas2D::landmarksChanged, [&] { ++landmark_signals; });
  QObject::connect(&canvas, &FigureCanvas2D::measurementsChanged, [&] { ++measurement_signals; });

  CardTargets targets;
  targets.id = "testa";
  targets.height_cm = 170.0;
  targets.height_class = "average";
  targets.build = "athletic";
  targets.bust_grade = "medium";
  canvas.setTargets(targets);

  // ---- a fresh image: defaults, nothing placed, no reading, no scale ----
  canvas.setImage(synthetic_figure());
  check(canvas.hasImage() && canvas.hasAlpha(), "image loaded with alpha");
  check(canvas.landmarks().placed.empty(), "fresh image: nothing placed");
  check(landmark_signals >= 1 && measurement_signals >= 1, "setImage signals");
  for (const BandReading& r : canvas.measurements()) {
    check(!r.has_reading, "no edges yet: no reading");
  }
  check(canvas.ruler().basis == ScaleBasis::None, "default frame: no scale basis");
  check(canvas.pixelBudgetText().contains(QStringLiteral("? mm")), "no scale: budget unknown");

  // ---- the contract's landmark JSON ----
  QString error;
  check(!canvas.setLandmarksJson(QJsonObject{{"bands", QJsonObject{}}}, &error) &&
            error.contains(QStringLiteral("frame")),
        "JSON without frame is refused");
  QJsonObject upside = placed_json();
  upside["frame"] = QJsonObject{{"centre_x", kCx}, {"floor_y", 10}, {"crown_y", 900}};
  check(!canvas.setLandmarksJson(upside, &error), "floor above crown is refused");
  const int before_signals = landmark_signals;
  check(canvas.setLandmarksJson(placed_json(), &error), "placed landmarks accepted");
  check(landmark_signals > before_signals, "landmarksChanged on set");
  const QJsonObject out = canvas.landmarksJson();
  check(out.value("frame").toObject().value("floor_y").toDouble() == kFloor &&
            out.value("bands").toObject().value("waist").toDouble() == 0.62 &&
            out.value("placed").toArray().size() == 6,
        "landmark JSON round-trips frame, bands and placed");
  check(!out.contains("id") && !out.contains("updated"), "JSON carries only the canvas fields");
  const RulerScale ruler = canvas.ruler();
  check(ruler.basis == ScaleBasis::CardHeight && ruler.cm_per_px &&
            near(*ruler.cm_per_px, 170.0 / 1100.0, 1e-9),
        "card_height ruler from crown-floor");

  // ---- alpha auto-fit ----
  check(canvas.autoFitAllEdges() == 3, "all three bands fitted from alpha");
  const auto& m = canvas.measurements();
  check(m[1].has_reading && near(m[1].measurement.width_units, 140, 2.5),
        "waist width from alpha ~140 px, got " + std::to_string(m[1].measurement.width_units));
  check(near(m[0].measurement.width_units, 200, 2.5), "bust width ~200 px");
  check(near(m[2].measurement.width_units, 210, 2.5), "hips width ~210 px");
  check(m[1].measurement.width_cm && near(*m[1].measurement.width_cm, 140 * 170.0 / 1100.0, 0.5),
        "waist in cm on the card-height ruler");
  check(m[1].measurement.confidence == Confidence::Low &&
            canvas.bandEdges()[1].alpha_spans == 3,
        "arms beside the waist: low, 3 spans");
  check(canvas.bandEdges()[2].alpha_spans == 1, "hips row has one span");
  check(m[0].target == "medium" && m[1].target == "no target", "targets: grade or no target");
  check(canvas.pixelBudgetText().contains(QStringLiteral("1 px = ")) &&
            !canvas.pixelBudgetText().contains(QStringLiteral("?")),
        "pixel budget with a scale: " + canvas.pixelBudgetText().toStdString());
  check(canvas.readingLines().size() == 4, "three band lines and a ratio line");
  // Numbers use a decimal point whatever the process locale is.
  const QRegularExpression point_decimal(QStringLiteral("1 px = \\d+\\.\\d\\d mm"));
  check(point_decimal.match(canvas.pixelBudgetText()).hasMatch(),
        "pixel budget uses a decimal point: " + canvas.pixelBudgetText().toStdString());
  check(canvas.readingLines().at(1).contains(QStringLiteral(".6 cm")),
        "reading line uses a decimal point: " + canvas.readingLines().at(1).toStdString());

  // ---- alpha-fit edges follow their row ----
  {
    QJsonObject moved = placed_json();
    moved["bands"] = QJsonObject{{"bust", 0.72}, {"waist", 0.58}, {"hips", 0.52}};
    canvas.setLandmarksJson(moved);
    // Row 1150 - 0.58 * 1100 = 512: the torso tapers from 140 px (row 468) to 210 (row 578).
    const double w = canvas.measurements()[1].measurement.width_units;
    check(near(w, 168, 3.0), "moved waist line re-fits the alpha edges (~168 px), got " +
                                 std::to_string(w));
    QJsonObject off = placed_json();
    off["frame"] = QJsonObject{{"centre_x", 5.0}, {"floor_y", kFloor}, {"crown_y", kCrown}};
    canvas.setLandmarksJson(off);
    check(!canvas.measurements()[1].has_reading && !canvas.bandEdges()[1].placed(),
          "centre over a transparent pixel: the fit is cleared, no stale reading");
    canvas.setLandmarksJson(placed_json());
    canvas.autoFitAllEdges();
    check(near(canvas.measurements()[1].measurement.width_units, 140, 2.5), "fit restored");
  }
  // A hand-dragged handle stops being an alpha fit and is not re-fitted.
  {
    const double row = 1150 - 0.52 * 1100;
    const QPointF h = canvas.imageToWidget({*canvas.bandEdges()[2].left, row});
    send_mouse(canvas, QEvent::MouseButtonPress, h, Qt::LeftButton, Qt::LeftButton);
    send_mouse(canvas, QEvent::MouseMove, h + QPointF(-10, 0), Qt::NoButton, Qt::LeftButton);
    send_mouse(canvas, QEvent::MouseButtonRelease, h + QPointF(-10, 0), Qt::LeftButton,
               Qt::NoButton);
    const EdgeHandles e = canvas.bandEdges()[2];
    check(!e.from_alpha && e.left && *e.left < 195.0 - 5.0, "dragged hip handle is hand-placed");
    check(canvas.measurements()[2].measurement.width_units > 215.0, "hip width grew by the drag");
    canvas.autoFitAllEdges();
  }

  // ---- profile and warp preview ----
  FigureProfile profile;
  profile.band(Band::Waist).width = 0.85;
  profile.band(Band::Hips).width = 1.10;
  profile.band(Band::Bust).width = 1.05;
  canvas.setProfile(profile);
  canvas.renderPreviewNow();
  check(!canvas.previewImage().isNull() && canvas.previewImage().size() == QSize(kW, kH),
        "full-size preview rendered");
  const double warped_waist = row_width(canvas.previewImage(), 468, kCx);
  check(near(warped_waist, 140 * 0.85, 3.0),
        "preview waist ~0.85x, got " + std::to_string(warped_waist));
  check(near(row_width(canvas.previewImage(), 1100, kCx - 50), 85, 1.0),
        "legs are untouched by the warp");
  const auto& after = canvas.previewMeasurements();
  check(near(after[1].measurement.width_units, m[1].measurement.width_units * 0.85, 1e-6),
        "preview reading = before x factor");

  // ---- frozen ruler while editing; a crown drag moves the live ruler only ----
  canvas.beginProfileEdit();
  check(canvas.profileEditActive(), "edit active");
  const QPointF crown_w = canvas.imageToWidget({kCx, kCrown});
  const QPointF grab_at(canvas.imageToWidget({kCx - 250, kCrown}).x(), crown_w.y());
  send_mouse(canvas, QEvent::MouseButtonPress, grab_at, Qt::LeftButton, Qt::LeftButton);
  send_mouse(canvas, QEvent::MouseMove, grab_at + QPointF(0, 40), Qt::NoButton, Qt::LeftButton);
  send_mouse(canvas, QEvent::MouseButtonRelease, grab_at + QPointF(0, 40), Qt::LeftButton,
             Qt::NoButton);
  check(canvas.landmarks().frame.crown_y > kCrown + 20, "crown line dragged down");
  check(!near(*canvas.liveRuler().cm_per_px, *ruler.cm_per_px, 1e-6), "live ruler moved");
  check(near(*canvas.ruler().cm_per_px, *ruler.cm_per_px, 1e-12), "ruler frozen during the edit");
  profile.height_scale = 1.03;
  canvas.setProfile(profile);
  check(near(*canvas.ruler().cm_per_px, *ruler.cm_per_px, 1e-12), "height_scale does not refit");
  // While editing, the throttled preview is a fast, downscaled one (longest side <= 900).
  {
    QEventLoop loop;
    QTimer::singleShot(80, &loop, &QEventLoop::quit);
    loop.exec();
    check(!canvas.previewImage().isNull() && canvas.previewImage().height() <= 900 &&
              canvas.previewImage().height() < kH,
          "throttled preview during an edit is downscaled");
  }
  canvas.endProfileEdit();
  check(!canvas.profileEditActive() &&
            near(*canvas.ruler().cm_per_px, *canvas.liveRuler().cm_per_px, 1e-12),
        "ruler follows the landmarks after the edit");
  canvas.setLandmarksJson(placed_json());  // put the crown back for the screenshot
  check(near(canvas.measurements()[1].measurement.width_units, 140, 2.5),
        "alpha edges re-fit after the crown moves back");

  // ---- side view: the handle distance is a depth ----
  canvas.setSide(true);
  check(canvas.measurements()[1].measurement.depth_units > 0 &&
            canvas.measurements()[1].measurement.width_units == 0,
        "side view reads depth");
  canvas.setSide(false);

  // ---- timing on a concept-art-sized image (reported, not asserted) ----
  {
    QImage big(1536, 2048, QImage::Format_ARGB32);
    big.fill(Qt::transparent);
    {
      QPainter p(&big);
      p.drawImage(QRectF(0, 0, 1536, 2048), synthetic_figure());
    }
    const QImage src = big.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const ImageFrame frame{768, kFloor * 2048 / kH, kCrown * 2048 / kH};
    FigureProfile p = profile;
    const PixelBuffer in{reinterpret_cast<const std::uint32_t*>(src.constBits()), src.width(),
                         src.height(), static_cast<int>(src.bytesPerLine() / 4)};
    const QSize fast_size = src.size().scaled(900, 900, Qt::KeepAspectRatio);
    QImage fast(fast_size, QImage::Format_ARGB32_Premultiplied);
    QImage full(src.size(), QImage::Format_ARGB32_Premultiplied);
    QElapsedTimer t;
    t.start();
    warp_pixels(in, MutablePixelBuffer{reinterpret_cast<std::uint32_t*>(fast.bits()), fast.width(),
                                       fast.height(), static_cast<int>(fast.bytesPerLine() / 4)},
                p, frame, false, Sampling::Nearest);
    const qint64 fast_ms = t.restart();
    warp_pixels(in, MutablePixelBuffer{reinterpret_cast<std::uint32_t*>(full.bits()), full.width(),
                                       full.height(), static_cast<int>(full.bytesPerLine() / 4)},
                p, frame, false, Sampling::Bilinear);
    const qint64 full_ms = t.elapsed();
    std::cout << "timing 1536x2048: fast preview " << fast.width() << "x" << fast.height()
              << " nearest " << fast_ms << " ms; full bilinear " << full_ms << " ms\n";
    check(!fast.isNull() && !full.isNull(), "timing renders produced images");
  }

  // ---- ghost, overlay, screenshot ----
  canvas.setGhost(true, 0.35);
  canvas.setOverlay(true);
  canvas.show();
  QApplication::processEvents();
  canvas.renderPreviewNow();
  const QPixmap shot = canvas.grab();
  check(!shot.isNull() && shot.size() == canvas.size(), "grab");
  canvas.setOverlay(false);
  const QImage bare = canvas.grab().toImage();
  check(bare != shot.toImage(), "overlay toggle changes the picture");
  canvas.setOverlay(true);

  QDir().mkpath(shots);
  const QString path = QDir(shots).filePath(QStringLiteral("canvas2d-smoke.png"));
  const bool saved = shot.save(path, "PNG");
  check(saved, "screenshot saved to " + path.toStdString());
  if (saved) {
    std::cout << "screenshot: " << path.toStdString() << " (" << shot.width() << "x"
              << shot.height() << ", " << QFileInfo(path).size() << " bytes)\n";
  }

  std::cout << "canvas2d_gui_smoke_test: " << (g_checks - g_failures) << "/" << g_checks
            << " checks passed\n";
  return g_failures == 0 ? 0 : 1;
}
