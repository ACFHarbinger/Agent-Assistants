// The 3D adapter. Only the view3d header is included here (see figure_lab_panes.hpp).

#include <QStringList>
#include <QWidget>

#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/view3d/figure_view3d.hpp"

namespace rp::dashboard::figure_lab {
namespace {

constexpr std::array<FigureView, 5> kViews{FigureView::Front, FigureView::Side, FigureView::Back,
                                           FigureView::ThreeQuarterLeft,
                                           FigureView::ThreeQuarterRight};

QString reading_text(const Measurement& m) {
  if (m.width_cm && m.depth_cm) {
    return QStringLiteral("W %1 x D %2 cm").arg(*m.width_cm, 0, 'f', 1).arg(*m.depth_cm, 0, 'f', 1);
  }
  return QStringLiteral("W %1 x D %2 units (no cm)")
      .arg(m.width_units, 0, 'f', 3)
      .arg(m.depth_units, 0, 'f', 3);
}

}  // namespace

Pane3D::Pane3D(QWidget* parent) : QObject(parent), view_(new FigureView3D(parent)) {
  view_->setObjectName(QStringLiteral("figureLabView3D"));
  connect(view_, &FigureView3D::measurementsChanged, this, &Pane3D::measurementsChanged);
  connect(view_, &FigureView3D::modelChanged, this, &Pane3D::modelChanged);
}

QWidget* Pane3D::widget() const { return view_; }

bool Pane3D::setGlbBytes(const QByteArray& bytes, const QString& label) {
  return view_->setGlbBytes(bytes, label);
}
QString Pane3D::lastError() const { return view_->lastError(); }
void Pane3D::clearModel() { view_->clearModel(); }
bool Pane3D::hasModel() const { return view_->hasModel(); }
QString Pane3D::modelLabel() const { return view_->modelLabel(); }
void Pane3D::setTargets(const CardTargets& targets) { view_->setTargets(targets); }
void Pane3D::setProfile(const FigureProfile& profile) { view_->setProfile(profile); }
FigureProfile Pane3D::profile() const { return view_->profile(); }

void Pane3D::setPlacedBands(const std::array<bool, 3>& placed) {
  placed_ = placed;
  view_->setPlacedBands(placed[0], placed[1], placed[2]);
}

void Pane3D::setViewIndex(int index) {
  if (index < 0 || index >= static_cast<int>(kViews.size())) index = 0;
  view_->setView(kViews[static_cast<std::size_t>(index)]);
}

int Pane3D::viewIndex() const {
  for (std::size_t i = 0; i < kViews.size(); ++i) {
    if (kViews[i] == view_->view()) return static_cast<int>(i);
  }
  return 0;
}

QStringList Pane3D::viewNames() {
  QStringList out;
  for (FigureView v : kViews) out << QString::fromLatin1(view_name(v));
  return out;
}

void Pane3D::setGhost(bool on, double opacity) { view_->setGhost(on, opacity); }
void Pane3D::setOverlay(bool on) { view_->setOverlay(on); }
void Pane3D::setTurntable(bool on) { view_->setTurntable(on); }
void Pane3D::beginEdit() { view_->beginProfileEdit(); }
void Pane3D::endEdit() { view_->endProfileEdit(); }
bool Pane3D::editing() const { return view_->profileEditActive(); }
void Pane3D::flush() { view_->flush(); }
QImage Pane3D::renderImage(const QSize& size) { return view_->renderImage(size); }

ViewReadings Pane3D::readings() const {
  ViewReadings out;
  out.available = view_->hasModel();
  if (!out.available) return out;
  const FigureReadings& r = view_->readings();
  const ScaleBasis basis = r.scale.basis;
  out.basis = QString::fromLatin1(scale_basis_name(basis));
  out.budget = pixelBudget();
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const auto& rb = r.original[i];
    const auto& ra = r.adjusted[i];
    ScreenReading& s = out.bands[i];
    s.present = rb.m.width_units > 0 || rb.m.depth_units > 0;
    s.target = QString::fromStdString(rb.target);
    s.basis = out.basis;
    if (!s.present) {
      s.before_text = QStringLiteral("no body part at this band");
      continue;
    }
    s.before_text = reading_text(rb.m);
    s.after_text = reading_text(ra.m);
    s.confidence = QString::fromLatin1(confidence_name(rb.m.confidence));
    for (const std::string& reason : rb.m.reasons) s.reasons << QString::fromStdString(reason);
    s.before_json = reading_json(rb.m, basis, true, true, placed_[i]);
    s.after_json = reading_json(ra.m, basis, true, true, placed_[i]);
  }
  auto ratios = [](const auto& readings, QJsonObject& into) {
    if (const auto v = width_ratio(readings, Band::Waist, Band::Hips); v && *v > 0 && *v < 100) {
      into.insert(QStringLiteral("waist_to_hips"), *v);
    }
    if (const auto v = width_ratio(readings, Band::Bust, Band::Waist); v && *v > 0 && *v < 100) {
      into.insert(QStringLiteral("bust_to_waist"), *v);
    }
  };
  ratios(r.original, out.ratios_before);
  ratios(r.adjusted, out.ratios_after);
  return out;
}

ScaleBasis Pane3D::scaleBasis() const {
  return view_->hasModel() ? view_->readings().scale.basis : ScaleBasis::None;
}

double Pane3D::modelHeight() const { return view_->hasModel() ? view_->originalMesh().height : 0; }

QString Pane3D::pixelBudget() const {
  if (!view_->hasModel()) return {};
  const auto& scale = view_->readings().scale;
  const QString basis = QString::fromLatin1(scale_basis_name(scale.basis));
  if (const auto mm = view_->millimetresPerPixel()) {
    return QStringLiteral("1 px = %1 mm (%2)").arg(*mm, 0, 'f', 2).arg(basis);
  }
  const QString note = QString::fromStdString(scale.note);
  return QStringLiteral("1 px = ? mm (%1)").arg(note.isEmpty() ? QStringLiteral("no scale") : note);
}

}  // namespace rp::dashboard::figure_lab
