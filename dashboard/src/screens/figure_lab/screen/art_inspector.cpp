#include "screens/figure_lab/screen/art_inspector.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::figure_lab {
namespace {
struct Projection {
  QImage image;
  ImageFrame frame;
};

Projection project_mesh(const FigureMesh& mesh, bool side, QColor colour) {
  // Always rasterize the original mesh at an orthographic preset. The visible
  // 3D viewport can be turning, using perspective, or showing a proposal.
  const auto view = side ? FigureView::Side : FigureView::Front;
  const auto f = fit_frame(1024, 1024, mesh, view_yaw_degrees(view), 1.04, 8, 0, 0);
  const auto mask = render_silhouette(mesh, f);
  QImage image(f.width, f.height, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  const auto edge = colour.rgba();
  colour.setAlpha(96);
  const auto fill = qPremultiply(colour.rgba());
  for (int y = 1; y < f.height - 1; ++y) {
    auto* out = reinterpret_cast<QRgb*>(image.scanLine(y));
    for (int x = 1; x < f.width - 1; ++x) {
      const auto i = y * f.width + x;
      if (mask[i]) {
        out[x] = mask[i - 1] && mask[i + 1] && mask[i - f.width] && mask[i + f.width]
                     ? fill : edge;
      }
    }
  }
  return {image, {f.floor_x, f.floor_y, f.screen_y(mesh.height)}};
}

QLabel* paragraph(QWidget* parent, const char* name) {
  auto* label = new QLabel(parent);
  label->setTextFormat(Qt::PlainText);
  label->setObjectName(QString::fromLatin1(name));
  label->setWordWrap(true);
  label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  return label;
}
}  // namespace

ArtInspector::ArtInspector(FigureLabWidget* lab, QComboBox* models)
    : QWidget(lab), lab_(lab), canvas_(lab->pane2d()->canvas()), models_(models) {
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* card = new QGroupBox(tr("Card comparison"), this);
  auto* info = new QVBoxLayout(card);
  height_ = paragraph(card, "studioHeightDiff");
  units_ = paragraph(card, "studioHeadUnits");
  bands_ = paragraph(card, "studioBandDiff");
  info->addWidget(height_);
  info->addWidget(units_);
  info->addWidget(bands_);
  auto* actions = new QHBoxLayout;
  auto* anchors = new QPushButton(tr("Confirm frame"), card);
  anchors->setObjectName("studioConfirmFrame");
  anchors->setToolTip(tr("Confirm the visible crown, centre and floor lines for this concept."));
  connect(anchors, &QPushButton::clicked, this, [this] {
    if (!canvas_->hasImage() || lab_->concept_may_be_masked()) return;
    auto lm = canvas_->landmarks();
    for (const auto* mark : {kPlacedCrown, kPlacedCentre, kPlacedFloor}) lm.mark_placed(mark);
    canvas_->setLandmarks(lm);
  });
  auto* fit = new QPushButton(tr("Fit view"), card);
  connect(fit, &QPushButton::clicked, canvas_, &FigureCanvas2D::fitToView);
  actions->addWidget(anchors);
  actions->addWidget(fit);
  info->addLayout(actions);
  layout->addWidget(card);

  auto* group = new QGroupBox(tr("Orthographic overlay"), this);
  auto* options = new QVBoxLayout(group);
  mesh_ = new QComboBox(group);
  mesh_->setObjectName("studioOverlayModel");
  mesh_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  mesh_->setMinimumContentsLength(12);
  connect(mesh_, &QComboBox::activated, models_, &QComboBox::setCurrentIndex);
  options->addWidget(mesh_);
  auto* row = new QHBoxLayout;
  overlay_ = new QCheckBox(tr("Silhouette"), group);
  overlay_->setObjectName("studioSilhouette");
  opacity_ = new QSlider(Qt::Horizontal, group);
  opacity_->setAccessibleName(tr("Silhouette opacity"));
  opacity_->setRange(5, 100);
  opacity_->setValue(65);
  connect(overlay_, &QCheckBox::toggled, this, [this](bool on) {
    if (on) lab_->ensure_art_model();
    project();
  });
  connect(opacity_, &QSlider::valueChanged, this, [this](int value) {
    canvas_->setSilhouetteOpacity(value / 100.);
  });
  canvas_->setSilhouetteOpacity(0.65);
  row->addWidget(overlay_);
  row->addWidget(opacity_, 1);
  options->addLayout(row);
  alignment_ = paragraph(group, "studioAlignment");
  options->addWidget(alignment_);
  layout->addWidget(group);
  connect(lab_->pane3d(), &Pane3D::modelChanged, this, [this] { project(); });
  connect(lab_, &FigureLabWidget::subjectChanged, this, [this] {
    if (active_ && overlay_->isChecked()) lab_->ensure_art_model();
    project();
  });
  connect(lab_, &FigureLabWidget::conceptReady, this, &ArtInspector::loadGuides);
  connect(canvas_, &FigureCanvas2D::guidesEdited, this, &ArtInspector::saveGuides);
}

void ArtInspector::loadGuides(const QString& key) {
  key_ = key.isEmpty() ? QString() :
      "guides_" + QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
  ArtGuides guides;
  if (!key_.isEmpty()) {
    const auto values = common::LayoutStore::load_filter_list("studio", key_.toStdString());
    for (int i = 0; i < 3 && i < values.size(); ++i) {
      bool ok = false;
      const double y = values[i].toDouble(&ok);
      if (ok && y >= 0 && y <= canvas_->image().height()) guides.marks[i] = y;
    }
  }
  canvas_->setArtGuides(guides);
  refresh();
}

void ArtInspector::saveGuides() const {
  if (key_.isEmpty() || lab_->concept_may_be_masked() || !canvas_->hasImage()) return;
  QStringList values;
  for (const auto& y : canvas_->artGuides().marks)
    values << (y ? QString::number(*y, 'g', 15) : QStringLiteral("-"));
  common::LayoutStore::save_filter_list("studio", key_.toStdString(), values);
}

void ArtInspector::setActive(bool active) {
  active_ = active;
  project();
  refresh();
}

void ArtInspector::setTolerance(double tolerance) {
  tolerance_ = tolerance;
  refresh();
}

void ArtInspector::project() {
  const auto ticket = ++generation_;
  canvas_->setSilhouette({}, {});
  side_ = canvas_->side();
  const QSignalBlocker block(mesh_);
  mesh_->clear();
  for (int i = 0; i < models_->count(); ++i) mesh_->addItem(models_->itemText(i));
  mesh_->setCurrentIndex(models_->currentIndex());
  const auto& original = lab_->pane3d()->originalMesh();
  const bool ready = !original.empty() && !original.truncated;
  overlay_->setEnabled(models_->count() > 0 && !original.truncated);
  opacity_->setEnabled(ready && overlay_->isChecked());
  if (!active_) return;
  if (!ready) {
    alignment_->setText(original.truncated ? tr("Incomplete mesh. Overlay unavailable.") :
                        models_->count() ? tr("Enable the silhouette to load the original model.") :
                                           tr("No model on this card."));
    return;
  }
  alignment_->setText(tr("Aligns the original mesh to the centre, crown and floor. Headwear can affect the fit."));
  if (!overlay_->isChecked()) return;
  auto* watcher = new QFutureWatcher<Projection>(this);
  connect(watcher, &QFutureWatcher<Projection>::finished, this, [this, ticket, watcher] {
    watcher->deleteLater();
    if (ticket != generation_) return;
    const auto result = watcher->result();
    canvas_->setSilhouette(result.image, result.frame);
  });
  watcher->setFuture(QtConcurrent::run(project_mesh, original, side_, ui::theme_color(this, "info")));
}

void ArtInspector::refresh() {
  if (!active_) return;
  if (side_ != canvas_->side()) project();
  if (overlay_->isChecked() && !lab_->pane3d()->hasModel() && models_->count() > 0)
    alignment_->setText(lab_->empty3d_label()->text());
  const bool ready = canvas_->hasImage() && !lab_->concept_may_be_masked();
  if (!ready) {
    height_->setText(canvas_->hasImage() ? tr("Masked concept. Measurements unavailable.") :
                                        tr("Select a concept to compare with the card."));
    units_->clear();
    bands_->clear();
    return;
  }
  const auto lm = canvas_->landmarks();
  const auto cmp = compare_height(lm, canvas_->targets(), canvas_->profile().height_scale, tolerance_);
  if (cmp) {
    height_->setText(tr("Card %1 cm   →   Preview %2 cm\n%3%4 cm  ·  %5 ±%6 cm")
        .arg(cmp->target_cm).arg(cmp->preview_cm, 0, 'f', 1)
        .arg(cmp->difference_cm > 0.0001 ? "+" : "").arg(cmp->difference_cm, 0, 'f', 1)
        .arg(cmp->within ? tr("within") : tr("outside")).arg(cmp->allowance_cm, 0, 'f', 1));
  } else {
    height_->setText(canvas_->targets().height_cm
        ? tr("Drag the crown and floor lines onto the figure, then confirm the frame.")
        : tr("No card height. Only pixel and ratio comparisons are available."));
  }
  const auto heads = canvas_->artGuides().headUnits(lm);
  units_->setText(heads ? tr("%1 heads  ·  crown to chin").arg(*heads, 0, 'f', 2)
                        : tr("Mark crown, chin and floor to measure in heads."));
  QStringList rows;
  for (int i = 0; i < 3; ++i) {
    const auto& before = canvas_->measurements()[i];
    const auto& after = canvas_->previewMeasurements()[i];
    QString value = tr("set edges");
    if (before.has_reading && after.has_reading) {
      const auto cm = reading_cm(before);
      const auto next = reading_cm(after);
      value = cm && next ? tr("%1 → %2 cm").arg(*cm, 0, 'f', 1).arg(*next, 0, 'f', 1)
                          : tr("%1 → %2 px").arg(qRound(reading_units(before))).arg(qRound(reading_units(after)));
    }
    rows << tr("%1   %2   ·   %3").arg(QString::fromLatin1(band_name(before.band)), value,
                                      QString::fromStdString(before.target));
  }
  bands_->setText(rows.join('\n'));
}
}  // namespace rp::dashboard::figure_lab
