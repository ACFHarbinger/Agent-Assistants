#include "screens/studio/model_editor.hpp"

#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;

ModelEditor::ModelEditor(fl::FigureLabWidget* lab, ModelLineup* lineup, QWidget* parent)
    : QWidget(parent), lab_(lab), lineup_(lineup) {
  setObjectName("studioModelEditor");
  timer_ = new QTimer(this);
  timer_->setSingleShot(true);
  timer_->setInterval(55);
  connect(timer_, &QTimer::timeout, this, &ModelEditor::preview);
  buildControls();
  clear(tr("Choose a model or open a local GLB."));
}

void ModelEditor::buildControls() {
  auto* page = new QVBoxLayout(this);
  page->setContentsMargins(0, 0, 0, 0);
  auto* header = new QHBoxLayout;
  variant_ = new QComboBox(this);
  variant_->setObjectName("editVariant");
  variant_->setAccessibleName(tr("Cast model"));
  variant_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  auto* open = new QPushButton(tr("Open GLB…"), this);
  calibrate_ = new QPushButton(tr("Set ruler in lineup"), this);
  calibrate_->setObjectName("editRuler");
  header->addWidget(variant_, 1);
  header->addWidget(open);
  header->addWidget(calibrate_);
  page->addLayout(header);

  auto* body = new QHBoxLayout;
  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setMinimumWidth(310);
  scroll->setMaximumWidth(375);
  controls_ = new QWidget;
  auto* rail = new QVBoxLayout(controls_);
  ui::theme_gaps(controls_, rail, nullptr, {"1", "0", "space_sm", "0"});
  const auto scale = [this](QGridLayout* grid, int row, int i, const QString& text, const QString& key) {
    auto* label = new QLabel(text, controls_);
    auto* slider = sliders_[i] = new QSlider(Qt::Horizontal, controls_);
    auto* box = fields_[i] = new QDoubleSpinBox(controls_);
    slider->setObjectName("edit" + key);
    slider->setAccessibleName(key);
    box->setObjectName("edit" + key + "Value");
    box->setAccessibleName(key + tr(" percent"));
    slider->setRange(i ? fl::kBandSliderMin : fl::kHeightSliderMin,
                     i ? fl::kBandSliderMax : fl::kHeightSliderMax);
    slider->setValue(1000);
    box->setRange(slider->minimum() / 10., slider->maximum() / 10.);
    box->setDecimals(1);
    box->setSingleStep(0.1);
    box->setSuffix("%");
    box->setValue(100.);
    box->setKeyboardTracking(false);
    grid->addWidget(label, row, 0);
    grid->addWidget(slider, row, 1);
    grid->addWidget(box, row, 2);
    grid->setColumnStretch(1, 1);
    connect(box, &QDoubleSpinBox::valueChanged, slider, [slider](double value) {
      slider->setValue(qRound(value * 10));
    });
    connect(slider, &QSlider::valueChanged, this, [this, box, i](int value) {
      box->setValue(value / 10.);
      if (syncing_) return;
      constexpr fl::Station station[]{fl::Station::Bust, fl::Station::Waist, fl::Station::Hips};
      focus_ = i ? station[(i - 1) / 2] : fl::Station::Crown;
      change();
    });
  };
  auto* height = new QGridLayout;
  scale(height, 0, 0, tr("Height"), "Height");
  rail->addLayout(height);
  const QStringList bands{tr("Bust"), tr("Waist"), tr("Hips")};
  const QStringList keys{"Bust", "Waist", "Hips"};
  for (int i = 0; i < 3; ++i) {
    auto* group = new QGroupBox(bands[i], controls_);
    auto* grid = new QGridLayout(group);
    ui::theme_grid_gaps(group, grid, "5", "3");
    scale(grid, 0, 1 + 2 * i, tr("Width"), keys[i] + "Width");
    scale(grid, 1, 2 + 2 * i, tr("Depth"), keys[i] + "Depth");
    auto* centre = centres_[i] = new QDoubleSpinBox(group);
    centre->setRange(1., 99.);
    centre->setSuffix("%");
    centre->setDecimals(2);
    centre->setSingleStep(0.1);
    centre->setKeyboardTracking(false);
    centre->setAccessibleName(bands[i] + tr(" station as a percentage of stature"));
    centre->setObjectName("edit" + keys[i] + "At");
    centre->setValue(initial_.band_at[i] * 100.);
    grid->addWidget(new QLabel(tr("Station above floor"), group), 2, 0, 1, 2);
    grid->addWidget(centre, 2, 2);
    connect(centre, &QDoubleSpinBox::valueChanged, this, [this, i] {
      if (syncing_) return;
      constexpr fl::Station station[]{fl::Station::Bust, fl::Station::Waist, fl::Station::Hips};
      focus_ = station[i];
      change();
    });
    rail->addWidget(group);
  }
  auto* actions = new QHBoxLayout;
  reset_ = new QPushButton(tr("Reset"), controls_);
  reset_->setObjectName("editReset");
  useLab_ = new QPushButton(tr("Copy Figure Lab"), controls_);
  actions->addWidget(reset_);
  actions->addWidget(useLab_);
  rail->addLayout(actions);
  rail->addStretch();
  scroll->setWidget(controls_);
  body->addWidget(scroll);
  auto* viewer = new QVBoxLayout;
  auto* row = new QHBoxLayout;
  camera_ = new QComboBox(this);
  camera_->setAccessibleName(tr("View"));
  camera_->setObjectName("editCamera");
  for (auto v : {std::pair{tr("Front"), 0}, {tr("Side"), 90}, {tr("Back"), 180},
                 {tr("¾ Left"), 45}, {tr("¾ Right"), -45}}) camera_->addItem(v.first, v.second);
  compare_ = new QComboBox(this);
  compare_->setObjectName("editCompare");
  compare_->setAccessibleName(tr("Compare to the source"));
  compare_->addItems({tr("Original ghost"), tr("Side by side"), tr("Edited only")});
  zoom_ = new QComboBox(this);
  zoom_->setAccessibleName(tr("Zoom"));
  for (int z : {1, 2, 4, 8, 16, 32}) zoom_->addItem(z == 1 ? tr("Fit") : tr("%1×").arg(z), z);
  row->addWidget(camera_, 1);
  row->addWidget(compare_, 1);
  row->addWidget(zoom_);
  viewer->addLayout(row);
  stage_ = new ModelStage(this);
  stage_->setObjectName("editStage");
  stage_->setAccessibleName(tr("Original and edited model at a fixed scale"));
  viewer->addWidget(stage_, 1);
  caption_ = new QLabel(this);
  caption_->setTextFormat(Qt::PlainText);
  caption_->setWordWrap(true);
  dimensions_ = new QLabel(this);
  dimensions_->setTextFormat(Qt::PlainText);
  dimensions_->setObjectName("editMeasurements");
  dimensions_->setWordWrap(true);
  viewer->addWidget(caption_);
  viewer->addWidget(dimensions_);
  body->addLayout(viewer, 1);
  page->addLayout(body, 1);

  auto* bottom = new QHBoxLayout;
  task_ = new QComboBox(this);
  task_->setAccessibleName(tr("Blender task"));
  task_->setObjectName("editTask");
  task_->addItems({tr("Sculpt"), tr("Split fused prop"), tr("Rig & weights")});
  handoffButton_ = new QPushButton(tr("Send to Blender…"), this);
  import_ = new QPushButton(tr("Import return…"), this);
  card_ = new QPushButton(tr("Review card…"), this);
  card_->setObjectName("editReviewCard");
  export_ = new QPushButton(tr("Export GLB…"), this);
  export_->setObjectName("editExport");
  bottom->addWidget(task_);
  bottom->addWidget(handoffButton_);
  bottom->addWidget(import_);
  bottom->addStretch();
  bottom->addWidget(card_);
  bottom->addWidget(export_);
  page->addLayout(bottom);
  status_ = new QLabel(this);
  status_->setObjectName("editStatus");
  status_->setTextFormat(Qt::PlainText);
  status_->setWordWrap(true);
  status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  page->addWidget(status_);

  connect(variant_, &QComboBox::currentIndexChanged, this, &ModelEditor::loadVariant);
  connect(lineup_, &ModelLineup::measured, this, [this](const QString& id) {
    if (isVisible() && id == id_ && !url_.isEmpty() && source_.ok() && !loading_)
      activate();
  });
  connect(open, &QPushButton::clicked, this, [this] {
    openLocal(QFileDialog::getOpenFileName(this, tr("Open a local draft"), {}, tr("GLB (*.glb)")));
  });
  connect(reset_, &QPushButton::clicked, this, [this] { setProfile(initial_); });
  connect(useLab_, &QPushButton::clicked, this, [this] { setProfile(lab_->shared_profile()); });
  for (auto* box : {camera_, compare_, zoom_})
    connect(box, &QComboBox::currentIndexChanged, this, &ModelEditor::updateView);
  connect(calibrate_, &QPushButton::clicked, this, [this] { emit calibrate(id_, variant_->currentIndex()); });
  connect(export_, &QPushButton::clicked, this, [this] { chooseExport(false); });
  connect(handoffButton_, &QPushButton::clicked, this, [this] { chooseExport(true); });
  connect(import_, &QPushButton::clicked, this, [this] {
    openLocal(QFileDialog::getOpenFileName(this, tr("Select the Blender return"),
              QFileInfo(handoff_.path).absolutePath(), tr("GLB (*.glb)")), true);
  });
  connect(card_, &QPushButton::clicked, this, &ModelEditor::review);
}

void ModelEditor::chooseExport(bool blender) {
  if (!ready()) return;
  const auto file = blender ? QFileDialog::getExistingDirectory(this, tr("Choose a handoff folder")) :
      QFileDialog::getSaveFileName(this, tr("Export a new GLB"), "edited.glb", tr("GLB (*.glb)"));
  if (!file.isEmpty()) exportTo(!blender && !file.endsWith(".glb", Qt::CaseInsensitive) ?
                              file + ".glb" : file, blender);
}
}  // namespace rp::dashboard::studio
