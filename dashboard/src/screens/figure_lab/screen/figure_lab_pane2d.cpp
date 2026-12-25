// The 2D adapter. Only the canvas2d header is included here (see figure_lab_panes.hpp).

#include <QImage>
#include <QJsonObject>
#include <QWidget>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"

namespace rp::dashboard::figure_lab {
namespace {

QString units_text(double px) { return QStringLiteral("%1 px").arg(px, 0, 'f', 0); }

QString reading_text(const BandReading& r) {
  if (!r.has_reading) return QString::fromStdString(r.status);
  const double px = reading_units(r);
  if (const auto cm = reading_cm(r)) {
    return QStringLiteral("%1 cm (%2)").arg(*cm, 0, 'f', 1).arg(units_text(px));
  }
  return units_text(px) + QStringLiteral(" (no cm)");
}

QStringList reasons_of(const Measurement& m) {
  QStringList out;
  for (const std::string& r : m.reasons) out << QString::fromStdString(r);
  return out;
}

}  // namespace

Pane2D::Pane2D(QWidget* parent) : QObject(parent), canvas_(new FigureCanvas2D(parent)) {
  canvas_->setObjectName(QStringLiteral("figureLabCanvas2D"));
  connect(canvas_, &FigureCanvas2D::landmarksChanged, this, &Pane2D::landmarksChanged);
  connect(canvas_, &FigureCanvas2D::measurementsChanged, this, &Pane2D::measurementsChanged);
}

QWidget* Pane2D::widget() const { return canvas_; }

void Pane2D::setImage(const QImage& image) { canvas_->setImage(image); }
void Pane2D::clearImage() { canvas_->setImage(QImage()); }
bool Pane2D::hasImage() const { return canvas_->hasImage(); }
QSize Pane2D::imageSize() const { return canvas_->image().size(); }
void Pane2D::setSide(bool side) { canvas_->setSide(side); }
bool Pane2D::side() const { return canvas_->side(); }
void Pane2D::setTargets(const CardTargets& targets) { canvas_->setTargets(targets); }
void Pane2D::setProfile(const FigureProfile& profile) { canvas_->setProfile(profile); }
FigureProfile Pane2D::profile() const { return canvas_->profile(); }

FigureProfile Pane2D::effectiveFor(const FigureProfile& base) const {
  if (!canvas_->hasImage()) return base;
  return effective_profile(base, canvas_->landmarks());
}

std::array<bool, 3> Pane2D::placedBands() const {
  const CanvasLandmarks lm = canvas_->landmarks();
  return {lm.band_placed(Band::Bust), lm.band_placed(Band::Waist), lm.band_placed(Band::Hips)};
}

void Pane2D::setGhost(bool on, double opacity) { canvas_->setGhost(on, opacity); }
void Pane2D::setOverlay(bool on) { canvas_->setOverlay(on); }
void Pane2D::beginEdit() { canvas_->beginProfileEdit(); }
void Pane2D::endEdit() { canvas_->endProfileEdit(); }
bool Pane2D::editing() const { return canvas_->profileEditActive(); }

QJsonObject Pane2D::landmarksJson() const { return canvas_->landmarksJson(); }
bool Pane2D::setLandmarksJson(const QJsonObject& json, QString* error) {
  return canvas_->setLandmarksJson(json, error);
}
void Pane2D::resetLandmarks() { canvas_->resetLandmarks(); }
int Pane2D::autoFitEdges() { return canvas_->autoFitAllEdges(); }

CanvasLandmarks Pane2D::landmarks() const { return canvas_->landmarks(); }

double Pane2D::frameHeightPx() const {
  const ImageFrame& f = canvas_->landmarks().frame;
  return f.floor_y - f.crown_y;
}

void Pane2D::setBandFractions(const std::array<double, 3>& bands) {
  CanvasLandmarks lm = canvas_->landmarks();
  lm.bands = bands;
  canvas_->setLandmarks(lm);
}

ViewReadings Pane2D::readings() const {
  ViewReadings out;
  out.available = canvas_->hasImage();
  if (!out.available) return out;
  const bool side = canvas_->side();
  const RulerScale ruler = canvas_->ruler();
  out.basis = QString::fromLatin1(scale_basis_name(ruler.basis));
  out.budget = canvas_->pixelBudgetText();
  const auto& before = canvas_->measurements();
  const auto& after = canvas_->previewMeasurements();
  const auto placed = placedBands();
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const BandReading& rb = before[i];
    const BandReading& ra = after[i];
    ScreenReading& s = out.bands[i];
    s.present = rb.has_reading;
    s.target = QString::fromStdString(rb.target);
    s.before_text = reading_text(rb);
    s.basis = QString::fromLatin1(scale_basis_name(rb.basis));
    if (!s.present) continue;
    s.after_text = reading_text(ra);
    s.confidence = QString::fromLatin1(confidence_name(rb.measurement.confidence));
    s.reasons = reasons_of(rb.measurement);
    s.before_json = reading_json(rb.measurement, rb.basis, !side, side, placed[i]);
    s.after_json = reading_json(ra.measurement, ra.basis, !side, side, placed[i]);
  }
  const QString suffix = side ? QStringLiteral("_depth") : QString();
  auto ratios = [&](const std::array<BandReading, 3>& r, QJsonObject& into) {
    if (const auto v = band_ratio(r, Band::Waist, Band::Hips); v && *v > 0 && *v < 100) {
      into.insert(QStringLiteral("waist_to_hips") + suffix, *v);
    }
    if (const auto v = band_ratio(r, Band::Bust, Band::Waist); v && *v > 0 && *v < 100) {
      into.insert(QStringLiteral("bust_to_waist") + suffix, *v);
    }
  };
  ratios(before, out.ratios_before);
  ratios(after, out.ratios_after);
  return out;
}

QString Pane2D::pixelBudget() const {
  return canvas_->hasImage() ? canvas_->pixelBudgetText() : QString();
}

QImage Pane2D::sourceImage() const { return canvas_->image(); }

QImage Pane2D::previewImage() const {
  const QImage preview = canvas_->previewImage();
  return preview.isNull() ? canvas_->image() : preview;
}

}  // namespace rp::dashboard::figure_lab
