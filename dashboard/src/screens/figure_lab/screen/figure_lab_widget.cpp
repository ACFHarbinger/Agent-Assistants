// Figure Lab screen: the widgets, the sliders and the one shared profile. Requests are in
// figure_lab_fetch.cpp.

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QSplitter>
#include <QScrollArea>
#include <QTabBar>
#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"
#include "screens/figure_lab/screen/art_inspector.hpp"
#include <QStackedWidget>
#include <QTabWidget>
#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "screens/figure_lab/core/honest.hpp"
#include "screens/figure_lab/core/m3.hpp"
#include "screens/figure_lab/screen/figure_lab_m3.hpp"
#include "screens/figure_lab/screen/figure_lab_m4.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/screen/figure_lab_traitmap.hpp"
#include "screens/figure_lab/screen/sketch_check_panel.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QKeyEvent>

namespace rp::dashboard::figure_lab {
namespace {

double factor(const QSlider* s) { return s->value() / 1000.0; }
int ticks(double f) { return static_cast<int>(std::lround(f * 1000.0)); }
QString percent(int value) { return QStringLiteral("%1 %").arg(value / 10.0, 0, 'f', 1); }

QLabel* wrapping_label(const QString& text, QWidget* parent) {
  auto* l = new QLabel(text, parent);
  l->setWordWrap(true);
  l->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return l;
}

enum Column { kColBand, kCol2D, kCol3D, kColConfidence, kColBasis, kColTarget, kColumns };

}  // namespace

FigureLabWidget::FigureLabWidget(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureLabWidget"));
  setFocusPolicy(Qt::StrongFocus);
  landmark_timer_.setSingleShot(true);
  landmark_timer_.setInterval(kLandmarkPostDelayMs);
  connect(&landmark_timer_, &QTimer::timeout, this, &FigureLabWidget::post_landmarks);
  readings_timer_.setSingleShot(true);
  readings_timer_.setInterval(40);
  connect(&readings_timer_, &QTimer::timeout, this, &FigureLabWidget::refresh_readings);

  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, nullptr, {"space_sm"});
  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_studio(), QStringLiteral("Studio"));
  tabs_->addTab(build_traitmap(), QStringLiteral("Trait map"));
  m3_ = new M3Panel(this);
  tabs_->addTab(m3_, QStringLiteral("M3"));
  m4_ = new M4Panel(this);
  tabs_->addTab(m4_, QStringLiteral("M4"));
  sketch_check_ = new SketchCheckPanel(this);
  tabs_->addTab(sketch_check_, QStringLiteral("Sketch check"));
  connect(sketch_check_, &SketchCheckPanel::cardSelected, this, [this](const QString& id) {
    if (!id.isEmpty() && id != current_id()) select_subject(id);
  });
  connect(sketch_check_, &SketchCheckPanel::statusMessage, this, &FigureLabWidget::set_status);
  connect(m3_, &M3Panel::profileEdited, this, &FigureLabWidget::apply_m3_profile);
  connect(m3_, &M3Panel::stationCopied, this, [this](double station) {
    lineup_station_ = station;
    if (pane2d_ && pane2d_->hasImage()) {
      pane2d_->setBandFractions({station + 0.10, station, station - 0.10});
    }
    refresh_m3();
    refresh_m4();
  });
  connect(m3_, &M3Panel::focalChanged, this, [this](int preset) {
    const FocalPreset p = preset == 2 ? FocalPreset::Portrait85
                                      : (preset == 1 ? FocalPreset::Game35 : FocalPreset::Orthographic);
    const double h = pane3d_ && pane3d_->hasModel() ? pane3d_->modelHeight() : 1.7;
    pane3d_->setCameraDistance(focal_camera_distance(p, h));
    refresh_readings();
  });
  connect(m3_, &M3Panel::restoreView, this, [this]() {
    pane3d_->setCameraDistance(0);
    pane3d_->setViewIndex(0);
    if (view_box_) view_box_->setCurrentIndex(0);
    refresh_readings();
  });
  connect(m4_, &M4Panel::profileEdited, this, &FigureLabWidget::apply_m4_profile);
  connect(m4_, &M4Panel::lightChanged, this, [this](int preset) {
    if (pane3d_) pane3d_->setLightPreset(preset);
  });
  connect(m4_, &M4Panel::yawChanged, this, [this](double yaw) {
    if (pane3d_) pane3d_->setYawDegrees(yaw);
  });
  connect(m4_, &M4Panel::wireChanged, this, [this](bool on) {
    if (pane3d_) pane3d_->setWire(on);
  });
  connect(m4_, &M4Panel::saveHandoffProposal, this, [this](const QString& note) {
    if (note_edit()) note_edit()->setText(note);
    save_proposal();
  });
  layout->addWidget(tabs_, 1);
  status_ = new QLabel(QStringLiteral("Draft tool: nothing here changes a card."), this);
  status_->setObjectName(QStringLiteral("figureLabStatus"));
  status_->setWordWrap(true);
  layout->addWidget(status_);
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
    if (index == 1 && !traitmap_requested_) reload_traitmap();
  });

  shared_ = slider_profile();
  update_empty_states();
  refresh_readings();
}

// ---- layout --------------------------------------------------------------------------------

QWidget* FigureLabWidget::build_studio() {
  auto* page = new QWidget(this);
  auto* outer = new QHBoxLayout(page);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* split = new QSplitter(Qt::Horizontal, page);
  outer->addWidget(split);

  // Left: subjects.
  subjects_list_ = new QTreeWidget(split);
  subjects_list_->setObjectName(QStringLiteral("figureLabSubjects"));
  subjects_list_->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Category"),
                                   QStringLiteral("Height"), QStringLiteral("Grades")});
  subjects_list_->setRootIsDecorated(false);
  subjects_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  subjects_list_->setMinimumWidth(150);
  subjects_list_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  connect(subjects_list_, &QTreeWidget::currentItemChanged, this,
          [this](QTreeWidgetItem* item, QTreeWidgetItem*) {
            if (!item) return;
            const QString id = item->data(0, Qt::UserRole).toString();
            for (int i = 0; i < subjects_.size(); ++i) {
              if (subjects_[i].id == id && i != current_) load_subject(i);
            }
          });

  // Centre: the two views side by side, the readings under them.
  auto* centre = new QSplitter(Qt::Vertical, split);
  auto* views = new QSplitter(Qt::Horizontal, centre);

  auto* box2d = new QWidget(views);
  auto* l2d = new QVBoxLayout(box2d);
  ui::theme_gaps(box2d, l2d, "space_xs", {"0"});
  auto* bar2d_top = new QHBoxLayout();
  ui::theme_gaps(box2d, bar2d_top, "space_xs");
  bar2d_top->addWidget(new QLabel(QStringLiteral("Concept"), box2d));
  concept_box_ = new QComboBox(box2d);
  concept_box_->setObjectName(QStringLiteral("figureLabConcept"));
  concept_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  concept_box_->setMinimumContentsLength(5);
  bar2d_top->addWidget(concept_box_, 1);
  l2d->addLayout(bar2d_top);
  auto* bar2d_actions = new QHBoxLayout();
  ui::theme_gaps(box2d, bar2d_actions, "space_xs");
  side_box_ = new QComboBox(box2d);
  side_box_->setObjectName(QStringLiteral("figureLabSide"));
  side_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  side_box_->setMinimumContentsLength(4);
  side_box_->addItems({QStringLiteral("Front"), QStringLiteral("Side")});
  side_box_->setToolTip(QStringLiteral("Front measures widths, side measures depths."));
  bar2d_actions->addWidget(side_box_);
  fit_edges_ = new QPushButton(QStringLiteral("Fit edges"), box2d);
  fit_edges_->setToolTip(QStringLiteral("Fit the band edges to the image's alpha outline. An "
                                        "alpha fit is an envelope (hair, arms, props count), so "
                                        "it reads low."));
  bar2d_actions->addWidget(fit_edges_);
  bar2d_actions->addStretch(1);
  l2d->addLayout(bar2d_actions);
  stack2d_ = new QStackedWidget(box2d);
  pane2d_ = new Pane2D(stack2d_);
  empty2d_ = new QLabel(stack2d_);
  empty2d_->setObjectName(QStringLiteral("figureLabEmpty2D"));
  empty2d_->setAlignment(Qt::AlignCenter);
  empty2d_->setWordWrap(true);
  stack2d_->addWidget(pane2d_->widget());
  stack2d_->addWidget(empty2d_);
  l2d->addWidget(stack2d_, 1);
  connect(concept_box_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0 && index != concept_) load_concept(index);
  });
  connect(side_box_, &QComboBox::currentIndexChanged, this,
          [this](int index) { set_side(index == 1); });
  connect(fit_edges_, &QPushButton::clicked, this, [this]() {
    const int fitted = pane2d_->autoFitEdges();
    set_status(fitted ? QStringLiteral("Fitted %1 band(s) to the alpha outline (an envelope: low "
                                       "confidence).")
                            .arg(fitted)
                      : QStringLiteral("No band could be fitted: the image has no alpha outline "
                                       "under the centre line."));
  });

  auto* box3d = new QWidget(views);
  view3d_box_ = box3d;
  auto* l3d = new QVBoxLayout(box3d);
  ui::theme_gaps(box3d, l3d, "space_xs", {"0"});
  auto* bar3d_top = new QHBoxLayout();
  ui::theme_gaps(box3d, bar3d_top, "space_xs");
  bar3d_top->addWidget(new QLabel(QStringLiteral("Model"), box3d));
  model_box_ = new QComboBox(box3d);
  model_box_->setObjectName(QStringLiteral("figureLabModel"));
  model_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  model_box_->setMinimumContentsLength(5);
  bar3d_top->addWidget(model_box_, 1);
  l3d->addLayout(bar3d_top);
  auto* bar3d_actions = new QHBoxLayout();
  ui::theme_gaps(box3d, bar3d_actions, "space_xs");
  view_box_ = new QComboBox(box3d);
  view_box_->setObjectName(QStringLiteral("figureLabView"));
  view_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  view_box_->setMinimumContentsLength(8);
  view_box_->addItems(Pane3D::viewNames());
  bar3d_actions->addWidget(view_box_);
  turntable_ = new QCheckBox(QStringLiteral("Turn"), box3d);
  turntable_->setToolTip(QStringLiteral("Turntable: 20 degrees a second."));
  bar3d_actions->addWidget(turntable_);
  bar3d_actions->addStretch(1);
  l3d->addLayout(bar3d_actions);
  stack3d_ = new QStackedWidget(box3d);
  pane3d_ = new Pane3D(stack3d_);
  empty3d_ = new QLabel(stack3d_);
  empty3d_->setObjectName(QStringLiteral("figureLabEmpty3D"));
  empty3d_->setAlignment(Qt::AlignCenter);
  empty3d_->setWordWrap(true);
  stack3d_->addWidget(pane3d_->widget());
  stack3d_->addWidget(empty3d_);
  l3d->addWidget(stack3d_, 1);
  connect(model_box_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0 && index != model_) load_model(index);
  });
  connect(view_box_, &QComboBox::currentIndexChanged, this,
          [this](int index) { pane3d_->setViewIndex(index); });
  connect(turntable_, &QCheckBox::toggled, this, [this](bool on) { pane3d_->setTurntable(on); });

  auto* bottom = new QWidget(centre);
  lower_panel_ = bottom;
  auto* lb = new QVBoxLayout(bottom);
  lb->setContentsMargins(0, 0, 0, 0);
  budget_ = new QLabel(bottom);
  budget_->setObjectName(QStringLiteral("figureLabBudget"));
  budget_->setWordWrap(true);
  lb->addWidget(budget_);
  honest_ = wrapping_label(QStringLiteral("Honest numbers: nothing loaded."), bottom);
  honest_->setObjectName(QStringLiteral("figureLabHonest"));
  lb->addWidget(honest_);
  evidence_ = wrapping_label(QStringLiteral("Evidence: click a reading."), bottom);
  evidence_->setObjectName(QStringLiteral("figureLabEvidence"));
  lb->addWidget(evidence_);
  readings_ = new QTableWidget(3, kColumns, bottom);
  readings_->setObjectName(QStringLiteral("figureLabReadings"));
  readings_->setHorizontalHeaderLabels({QStringLiteral("Band"), QStringLiteral("2D concept"),
                                        QStringLiteral("3D model"), QStringLiteral("Confidence"),
                                        QStringLiteral("Scale basis"),
                                        QStringLiteral("Card target")});
  readings_->verticalHeader()->setVisible(false);
  readings_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  readings_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  readings_->horizontalHeader()->setSectionResizeMode(kColBand, QHeaderView::ResizeToContents);
  readings_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // Always room for the three bands.
  readings_->setMinimumHeight(readings_->horizontalHeader()->sizeHint().height() +
                              3 * readings_->verticalHeader()->defaultSectionSize() +
                              2 * readings_->frameWidth() + 2);
  lb->addWidget(readings_);
  connect(readings_, &QTableWidget::cellClicked, this, &FigureLabWidget::show_evidence);

  centre->setStretchFactor(0, 4);
  centre->setStretchFactor(1, 1);

  // Right: the sliders.
  auto* inspector = new QScrollArea(split);
  inspector->setWidgetResizable(true);
  inspector->setFrameShape(QFrame::NoFrame);
  inspector->setMinimumWidth(268);
  inspector->setWidget(build_sliders());
  views->setSizes({270, 270});
  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 5);
  split->setStretchFactor(2, 1);
  split->setSizes({165, 535, 290});

  connect(pane2d_, &Pane2D::landmarksChanged, this, &FigureLabWidget::on_landmarks_changed);
  connect(pane2d_, &Pane2D::measurementsChanged, this, [this]() { readings_timer_.start(); });
  connect(pane3d_, &Pane3D::measurementsChanged, this, [this]() { readings_timer_.start(); });
  connect(pane3d_, &Pane3D::modelChanged, this, [this]() { readings_timer_.start(); });
  return page;
}

QSlider* FigureLabWidget::make_slider(int lo, int hi) {
  auto* s = new QSlider(Qt::Horizontal, this);
  s->setRange(lo, hi);
  s->setValue(1000);
  s->setSingleStep(5);
  s->setPageStep(25);
  return s;
}

void FigureLabWidget::connect_slider(QSlider* slider, QLabel* value) {
  value->setText(percent(slider->value()));
  value->setMinimumWidth(48);
  connect(slider, &QSlider::sliderPressed, this, &FigureLabWidget::begin_edit);
  connect(slider, &QSlider::sliderReleased, this, &FigureLabWidget::end_edit);
  connect(slider, &QSlider::valueChanged, this, [this, slider, value](int v) {
    value->setText(percent(v));
    on_slider_moved(slider);
  });
}

QWidget* FigureLabWidget::build_sliders() {
  auto* panel = new QWidget(this);
  panel->setObjectName(QStringLiteral("figureLabSliders"));
  auto* layout = new QVBoxLayout(panel);
  controls_ = layout;
  ui::theme_gaps(panel, layout, "space_sm", {"space_xs", "0", "0", "0"});

  auto* shape = new QGroupBox(QStringLiteral("Proportions (preview only)"), panel);
  auto* form = new QFormLayout(shape);
  form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  ui::theme_grid_gaps(shape, form, "space_sm", "space_xs");
  shape_form_ = form;
  auto row = [&](const QString& label, QSlider* slider, const QString& tip) {
    auto* holder = new QWidget(shape);
    auto* h = new QHBoxLayout(holder);
    ui::theme_gaps(holder, h, "space_xs", {"0"});
    auto* value = new QLabel(holder);
    h->addWidget(slider, 1);
    h->addWidget(value);
    slider->setParent(holder);
    slider->setToolTip(tip);
    connect_slider(slider, value);
    form->addRow(label, holder);
  };
  height_ = make_slider(kHeightSliderMin, kHeightSliderMax);
  height_->setObjectName(QStringLiteral("figureLabHeight"));
  row(QStringLiteral("Height"), height_, QStringLiteral("Height scale about the floor."));
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const QString name = QString::fromLatin1(band_name(b));
    QString title = name;
    title[0] = title[0].toUpper();
    width_[i] = make_slider(kBandSliderMin, kBandSliderMax);
    width_[i]->setObjectName(QStringLiteral("figureLabWidth_") + name);
    depth_[i] = make_slider(kBandSliderMin, kBandSliderMax);
    depth_[i]->setObjectName(QStringLiteral("figureLabDepth_") + name);
    row(title + QStringLiteral(" width"), width_[i],
        QStringLiteral("Width at the %1, across the front (x).").arg(name));
    row(title + QStringLiteral(" depth"), depth_[i],
        QStringLiteral("Depth at the %1, front to back (z; the side view).").arg(name));
  }
  ratio_lock_ = new QCheckBox(QStringLiteral("Lock waist : hip width"), shape);
  ratio_lock_->setObjectName(QStringLiteral("figureLabRatioLock"));
  ratio_lock_->setToolTip(QStringLiteral("While on, moving the waist or hip width moves the other "
                                         "so their ratio stays as it was when you locked it."));
  form->addRow(ratio_lock_);
  connect(ratio_lock_, &QCheckBox::toggled, this, [this](bool on) {
    const double hip = factor(width_[static_cast<std::size_t>(Band::Hips)]);
    lock_ratio_ = on && hip > 0 ? factor(width_[static_cast<std::size_t>(Band::Waist)]) / hip : 1.0;
  });
  reset_ = new QPushButton(QStringLiteral("Reset proportions"), shape);
  form->addRow(reset_);
  connect(reset_, &QPushButton::clicked, this, &FigureLabWidget::reset_profile);
  layout->addWidget(shape);

  auto* look = new QGroupBox(QStringLiteral("Display"), panel);
  auto* lf = new QFormLayout(look);
  lf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  ui::theme_grid_gaps(look, lf, "space_sm", "space_xs");
  ghost_ = new QCheckBox(QStringLiteral("Ghost of the original"), look);
  ghost_->setChecked(true);
  ghost_opacity_ = new QSlider(Qt::Horizontal, look);
  ghost_opacity_->setRange(5, 90);
  ghost_opacity_->setValue(35);
  overlay_ = new QCheckBox(QStringLiteral("Measurement overlay"), look);
  overlay_->setChecked(true);
  lf->addRow(ghost_);
  lf->addRow(QStringLiteral("Ghost opacity"), ghost_opacity_);
  lf->addRow(overlay_);
  heels_ = new QCheckBox(QStringLiteral("Heels on"), look);
  heels_->setObjectName(QStringLiteral("figureLabHeels"));
  heels_->setChecked(true);
  heels_->setToolTip(QStringLiteral("Off subtracts the heel offset from stature. Display only."));
  lf->addRow(heels_);
  connect(heels_, &QCheckBox::toggled, this, [this](bool) { readings_timer_.start(); });
  mirror_ = new QCheckBox(QStringLiteral("Mesh mirror overlay"), look);
  mirror_->setObjectName(QStringLiteral("figureLabMirror"));
  lf->addRow(mirror_);
  connect(mirror_, &QCheckBox::toggled, this, [this](bool on) { pane3d_->setMirrorOverlay(on); });
  parts_ = new QCheckBox(QStringLiteral("Parts mesh"), look);
  parts_->setObjectName(QStringLiteral("figureLabParts"));
  parts_->setEnabled(false);
  parts_->setToolTip(QStringLiteral("Shown only when a *_parts.glb exists. Otherwise the plate stays a single outline."));
  lf->addRow(parts_);
  connect(parts_, &QCheckBox::toggled, this, [this](bool) { load_model(model_); });
  auto apply_ghost = [this]() {
    const double opacity = ghost_opacity_->value() / 100.0;
    pane2d_->setGhost(ghost_->isChecked(), opacity);
    pane3d_->setGhost(ghost_->isChecked(), opacity);
  };
  connect(ghost_, &QCheckBox::toggled, this, apply_ghost);
  connect(ghost_opacity_, &QSlider::valueChanged, this, apply_ghost);
  connect(overlay_, &QCheckBox::toggled, this, [this](bool on) {
    pane2d_->setOverlay(on);
    pane3d_->setOverlay(on);
  });
  layout->addWidget(look);

  auto* save = new QGroupBox(QStringLiteral("Proposal for Overseer Cross"), panel);
  proposal_group_ = save;
  auto* sv = new QVBoxLayout(save);
  ui::theme_gaps(save, sv, "space_xs");
  source_box_ = new QComboBox(save);
  source_box_->setObjectName(QStringLiteral("figureLabProposalSource"));
  source_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  source_box_->setMinimumContentsLength(12);
  source_box_->addItems({QStringLiteral("Readings from the 2D concept"),
                         QStringLiteral("Readings from the 3D model")});
  sv->addWidget(source_box_);
  note_ = new QLineEdit(save);
  note_->setObjectName(QStringLiteral("figureLabNote"));
  note_->setPlaceholderText(QStringLiteral("Note, e.g. softer hips"));
  note_->setMaxLength(2000);
  sv->addWidget(note_);
  save_ = new QPushButton(QStringLiteral("Save as proposal"), save);
  save_->setObjectName(QStringLiteral("figureLabSave"));
  save_->setToolTip(QStringLiteral("Stores the profile with before/after readings as a draft "
                                   "proposal. No card is changed."));
  sv->addWidget(save_);
  reply_ = wrapping_label(QString(), save);
  reply_->setObjectName(QStringLiteral("figureLabReply"));
  sv->addWidget(reply_);
  connect(save_, &QPushButton::clicked, this, &FigureLabWidget::save_proposal);
  replay_ = new QPushButton(QStringLiteral("Replay last proposal"), save);
  replay_->setObjectName(QStringLiteral("figureLabReplay"));
  sv->addWidget(replay_);
  connect(replay_, &QPushButton::clicked, this, &FigureLabWidget::replay_proposal);
  layout->addWidget(save);
  layout->addStretch(1);
  return panel;
}

QWidget* FigureLabWidget::build_traitmap() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* bar = new QHBoxLayout();
  x_box_ = new QComboBox(page);
  x_box_->setObjectName(QStringLiteral("figureLabTraitX"));
  y_box_ = new QComboBox(page);
  y_box_->setObjectName(QStringLiteral("figureLabTraitY"));
  split_box_ = new QComboBox(page);
  split_box_->setObjectName(QStringLiteral("figureLabTraitSplit"));
  bar->addWidget(new QLabel(QStringLiteral("Across"), page));
  bar->addWidget(x_box_);
  bar->addWidget(new QLabel(QStringLiteral("Down"), page));
  bar->addWidget(y_box_);
  bar->addWidget(new QLabel(QStringLiteral("Split by"), page));
  bar->addWidget(split_box_);
  auto* reload = new QPushButton(QStringLiteral("Reload"), page);
  bar->addWidget(reload);
  bar->addStretch(1);
  layout->addLayout(bar);
  refresh_pickers(nullptr);
  x_box_->setCurrentText(QStringLiteral("height_class"));
  y_box_->setCurrentText(QStringLiteral("build"));
  split_box_->setCurrentIndex(0);
  for (QComboBox* box : {x_box_, y_box_, split_box_}) {
    connect(box, &QComboBox::activated, this, [this](int) { reload_traitmap(); });
  }
  connect(reload, &QPushButton::clicked, this, &FigureLabWidget::reload_traitmap);

  auto* body = new QHBoxLayout();
  grid_ = new TraitMapGrid(page);
  body->addWidget(grid_, 3);
  auto* side = new QVBoxLayout();
  unknown_ = wrapping_label(QString(), page);
  unknown_->setObjectName(QStringLiteral("figureLabUnknown"));
  side->addWidget(unknown_);
  side->addWidget(new QLabel(QStringLiteral("Empty cells (no character card):"), page));
  empty_list_ = new QListWidget(page);
  empty_list_->setObjectName(QStringLiteral("figureLabEmptyCells"));
  side->addWidget(empty_list_, 1);
  body->addLayout(side, 1);
  layout->addLayout(body, 1);
  traitmap_status_ = wrapping_label(
      QStringLiteral("Counts game characters from the cards only. Colour is the count (light = "
                     "few, dark = many); hatched cells are empty."),
      page);
  layout->addWidget(traitmap_status_);
  connect(grid_, &TraitMapGrid::cellClicked, this,
          [this](const QStringList& ids, const QString& x, const QString& y) {
            if (ids.isEmpty()) {
              set_status(QStringLiteral("%1 x %2 is empty: no character card has that pair.").arg(x, y));
              if (m4_) m4_->setEmptyCell(x, y);
              return;
            }
            select_subjects(ids);
            set_status(QStringLiteral("Selected %1 subject(s) of %2 x %3 in the subject list.")
                           .arg(ids.size())
                           .arg(x, y));
          });
  return page;
}

void FigureLabWidget::refresh_pickers(const TraitMap* map) {
  const QStringList fields = traitmap_fields(map);
  const QString x = x_box_->currentText();
  const QString y = y_box_->currentText();
  const QString split = split_box_->currentText();
  for (QComboBox* box : {x_box_, y_box_, split_box_}) {
    const QSignalBlocker block(box);
    box->clear();
    if (box == split_box_) box->addItem(QStringLiteral("(none)"));
    box->addItems(fields);
  }
  const QSignalBlocker bx(x_box_), by(y_box_), bs(split_box_);
  x_box_->setCurrentText(map && !map->x_field.isEmpty() ? map->x_field : x);
  y_box_->setCurrentText(map && !map->y_field.isEmpty() ? map->y_field : y);
  if (map) {
    split_box_->setCurrentText(map->split_field.isEmpty() ? QStringLiteral("(none)") : map->split_field);
  } else if (!split.isEmpty()) {
    split_box_->setCurrentText(split);
  }
}

// ---- tabs and selection --------------------------------------------------------------------

void FigureLabWidget::show_studio() { tabs_->setCurrentIndex(0); }

void FigureLabWidget::set_art_mode(bool enabled) {
  const bool leaving_art = art_mode_ && !enabled;
  if (enabled && !art_inspector_) {
    art_inspector_ = new ArtInspector(this, model_box_);
    controls_->insertWidget(0, art_inspector_);
    tabs_->setTabText(0, tr("Compare"));
    tabs_->setTabText(2, tr("Adjust"));
    tabs_->setTabText(3, tr("Versions"));
    tabs_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  }
  art_mode_ = enabled;
  if (enabled) {
    show_studio();
    turntable_->setChecked(false);
  }
  tabs_->tabBar()->setVisible(!enabled);
  subjects_list_->setVisible(!enabled);
  view3d_box_->setVisible(!enabled);
  lower_panel_->setVisible(!enabled);
  proposal_group_->setVisible(!enabled);
  heels_->setVisible(!enabled);
  mirror_->setVisible(!enabled);
  parts_->setVisible(!enabled);
  pane2d_->canvas()->setArtTools(enabled);
  if (art_inspector_) {
    art_inspector_->setVisible(enabled);
    art_inspector_->setActive(enabled);
  }
  update_art_controls();
  if (leaving_art) {
    if (pane3d_->hasModel()) {
      load_model_landmarks();
      measure_makers();
    } else {
      ensure_art_model();
    }
  }
  push_profile();
}

void FigureLabWidget::update_art_controls() {
  const bool side = side_box_->currentIndex() == 1;
  for (int i = 0; i < 3; ++i) {
    shape_form_->setRowVisible(1 + 2 * i, !art_mode_ || !side);
    shape_form_->setRowVisible(2 + 2 * i, !art_mode_ || side);
  }
  shape_form_->setRowVisible(ratio_lock_, !art_mode_ || !side);
}

void FigureLabWidget::set_art_reference(double height_cm, double tolerance) {
  pane2d_->canvas()->setReference(height_cm, tolerance);
  if (art_inspector_) art_inspector_->setTolerance(tolerance);
}
void FigureLabWidget::show_traitmap() { tabs_->setCurrentIndex(1); }
void FigureLabWidget::show_sketch_check() { tabs_->setCurrentWidget(sketch_check_); }

const Subject* FigureLabWidget::current_subject() const {
  return current_ >= 0 && current_ < subjects_.size() ? &subjects_[current_] : nullptr;
}

QString FigureLabWidget::current_id() const {
  const Subject* s = current_subject();
  return s ? s->id : QString();
}

QStringList FigureLabWidget::selected_ids() const {
  QStringList out;
  for (const QTreeWidgetItem* item : subjects_list_->selectedItems()) {
    out << item->data(0, Qt::UserRole).toString();
  }
  return out;
}

bool FigureLabWidget::select_subject(const QString& id) {
  for (int row = 0; row < subjects_list_->topLevelItemCount(); ++row) {
    QTreeWidgetItem* item = subjects_list_->topLevelItem(row);
    if (item->data(0, Qt::UserRole).toString() == id) {
      subjects_list_->clearSelection();
      subjects_list_->setCurrentItem(item);
      item->setSelected(true);
      return true;
    }
  }
  return false;
}

void FigureLabWidget::request_subject(const QString& id) {
  if (id.isEmpty()) return;
  if (subjects_loaded()) {
    pending_id_.clear();
    if (!select_subject(id)) set_status(QStringLiteral("%1 is not among the subjects.").arg(id));
    return;
  }
  // The list is not filled yet: apply_subjects selects it once the reply is in.
  pending_id_ = id;
}

void FigureLabWidget::select_subjects(const QStringList& ids) {
  QTreeWidgetItem* first = nullptr;
  {
    const QSignalBlocker block(subjects_list_);
    subjects_list_->clearSelection();
    for (int row = 0; row < subjects_list_->topLevelItemCount(); ++row) {
      QTreeWidgetItem* item = subjects_list_->topLevelItem(row);
      if (ids.contains(item->data(0, Qt::UserRole).toString())) {
        item->setSelected(true);
        if (!first) first = item;
      }
    }
  }
  if (!first) return;
  subjects_list_->scrollToItem(first);
  const QString id = first->data(0, Qt::UserRole).toString();
  for (int i = 0; i < subjects_.size(); ++i) {
    if (subjects_[i].id == id && i != current_) {
      const QSignalBlocker block(subjects_list_);
      subjects_list_->setCurrentItem(first, 0, QItemSelectionModel::NoUpdate);
      load_subject(i);
    }
  }
}

// ---- profile ---------------------------------------------------------------------------------

QSlider* FigureLabWidget::band_slider(Band band, bool depth) const {
  return depth ? depth_[static_cast<std::size_t>(band)] : width_[static_cast<std::size_t>(band)];
}

FigureProfile FigureLabWidget::slider_profile() const {
  FigureProfile p;
  if (!height_) return p;
  p.height_scale = factor(height_);
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    p.bands[i].width = factor(width_[i]);
    p.bands[i].depth = factor(depth_[i]);
  }
  return p;
}

void FigureLabWidget::on_slider_moved(QSlider* slider) {
  const QSlider* waist = width_[static_cast<std::size_t>(Band::Waist)];
  const QSlider* hips = width_[static_cast<std::size_t>(Band::Hips)];
  if (!syncing_ && ratio_lock_ && ratio_lock_->isChecked() && (slider == waist || slider == hips)) {
    const double lo = kBandSliderMin / 1000.0;
    const double hi = kBandSliderMax / 1000.0;
    syncing_ = true;
    if (slider == waist) {
      const auto [moved, partner] = lock_partner(factor(waist), lock_ratio_, lo, hi);
      width_[static_cast<std::size_t>(Band::Hips)]->setValue(ticks(partner));
      width_[static_cast<std::size_t>(Band::Waist)]->setValue(ticks(moved));
    } else {
      const auto [moved, partner] = lock_partner(factor(hips), 1.0 / lock_ratio_, lo, hi);
      width_[static_cast<std::size_t>(Band::Waist)]->setValue(ticks(partner));
      width_[static_cast<std::size_t>(Band::Hips)]->setValue(ticks(moved));
    }
    syncing_ = false;
  }
  if (!syncing_) push_profile();
}

// Both views get the same profile: the sliders, with band heights from the canvas's placed
// landmarks when a concept is shown, else from the model's stored landmarks, else defaults.
void FigureLabWidget::push_profile() {
  if (pushing_ || !pane2d_ || !pane3d_) return;
  pushing_ = true;
  FigureProfile base = slider_profile();
  std::array<bool, 3> placed3d{false, false, false};
  if (!pane2d_->hasImage() && model_bands_) {
    base.band_at = *model_bands_;
    placed3d = model_placed_;
  }
  shared_ = pane2d_->effectiveFor(base);
  pane2d_->setProfile(shared_);
  if (!art_mode_) {
    pane3d_->setPlacedBands(placed3d);
    pane3d_->setProfile(shared_);
  }
  pushing_ = false;
  readings_timer_.start();
}

void FigureLabWidget::reset_profile() {
  syncing_ = true;
  height_->setValue(1000);
  for (std::size_t i = 0; i < 3; ++i) {
    width_[i]->setValue(1000);
    depth_[i]->setValue(1000);
  }
  syncing_ = false;
  lock_ratio_ = 1.0;
  push_profile();
}

void FigureLabWidget::set_ratio_lock(bool on) { ratio_lock_->setChecked(on); }
bool FigureLabWidget::ratio_locked() const { return ratio_lock_->isChecked(); }

void FigureLabWidget::begin_edit() {
  if (edits_++ == 0) {
    pane2d_->beginEdit();
    if (!art_mode_) pane3d_->beginEdit();
  }
}

void FigureLabWidget::end_edit() {
  if (edits_ == 0) return;
  if (--edits_ == 0) {
    pane2d_->endEdit();
    if (!art_mode_) pane3d_->endEdit();
    readings_timer_.start();
  }
}

void FigureLabWidget::set_proposal_source(int source) { source_box_->setCurrentIndex(source == 1 ? 1 : 0); }
int FigureLabWidget::proposal_source() const { return source_box_->currentIndex(); }

QString FigureLabWidget::proposal_asset() const {
  return proposal_source() == 1 ? model_asset_ : concept_asset_;
}

QJsonObject FigureLabWidget::proposal_body_now(const QString& note) const {
  const ViewReadings r = proposal_source() == 1 ? pane3d_->readings() : pane2d_->readings();
  return proposal_body(current_id(), proposal_asset(), note, shared_, r);
}

// ---- readings --------------------------------------------------------------------------------

void FigureLabWidget::refresh_readings() {
  if (!readings_) return;
  if (art_mode_) {
    art_inspector_->refresh();
    return;
  }
  pane3d_->flush();
  const ViewReadings r2 = pane2d_->readings();
  const ViewReadings r3 = pane3d_->readings();
  const QColor bad(0xd0, 0x3b, 0x3b, 70);
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const int row = static_cast<int>(i);
    const ScreenReading& a = r2.bands[i];
    const ScreenReading& c = r3.bands[i];
    auto cell = [&](int col, const QString& text, const QString& tip = QString(), bool flag = false) {
      auto* item = new QTableWidgetItem(text);
      item->setToolTip(tip.isEmpty() ? text : tip);
      if (flag) item->setBackground(bad);
      readings_->setItem(row, col, item);
    };
    auto view_text = [](const ViewReadings& v, const ScreenReading& s, const QString& none) {
      if (!v.available) return none;
      if (!s.present) return s.before_text.isEmpty() ? QStringLiteral("no reading") : s.before_text;
      return s.after_text == s.before_text ? s.before_text
                                           : s.before_text + QStringLiteral("  ->  ") + s.after_text;
    };
    auto conf = [](const ViewReadings& v, const ScreenReading& s) {
      if (!v.available) return QStringLiteral("-");
      if (!s.present) return QStringLiteral("none");
      return s.confidence == QStringLiteral("unreliable") ? QStringLiteral("UNRELIABLE") : s.confidence;
    };
    const bool unreliable = (a.present && a.confidence == QStringLiteral("unreliable")) ||
                            (c.present && c.confidence == QStringLiteral("unreliable"));
    QStringList why;
    if (!a.reasons.isEmpty()) why << QStringLiteral("2D: ") + a.reasons.join(QStringLiteral("; "));
    if (!c.reasons.isEmpty()) why << QStringLiteral("3D: ") + c.reasons.join(QStringLiteral("; "));
    cell(kColBand, QString::fromLatin1(band_name(b)));
    cell(kCol2D, view_text(r2, a, QStringLiteral("no concept")), a.reasons.join(QStringLiteral("\n")),
         a.present && a.confidence == QStringLiteral("unreliable"));
    cell(kCol3D, view_text(r3, c, QStringLiteral("no model")), c.reasons.join(QStringLiteral("\n")),
         c.present && c.confidence == QStringLiteral("unreliable"));
    cell(kColConfidence, QStringLiteral("2D %1 | 3D %2").arg(conf(r2, a), conf(r3, c)),
         why.join(QStringLiteral("\n")), unreliable);
    cell(kColBasis, QStringLiteral("2D %1 | 3D %2")
                        .arg(r2.available ? r2.basis : QStringLiteral("-"),
                             r3.available ? r3.basis : QStringLiteral("-")),
         QStringLiteral("A length in cm needs card_height (crown and floor placed, card height "
                        "known) or model_metres. 'none' shows units and ratios only."));
    QString target = a.target.isEmpty() ? c.target : a.target;
    if (target.isEmpty()) {
      const Subject* s = current_subject();
      target = b == Band::Bust && s && !s->targets.bust_grade.empty()
                   ? QString::fromStdString(s->targets.bust_grade)
                   : QStringLiteral("no target");
    }
    cell(kColTarget, target, QStringLiteral("The card's grade; cards hold no centimetres for "
                                            "bust, waist or hips."));
  }
  QStringList budget;
  if (r2.available) budget << QStringLiteral("2D: ") + r2.budget;
  if (r3.available) budget << QStringLiteral("3D: ") + r3.budget;
  if (pane2d_->editing() || pane3d_->editing()) budget << QStringLiteral("ruler frozen while editing");
  budget_->setText(budget.isEmpty() ? QStringLiteral("1 px = ? mm (nothing loaded)")
                                    : budget.join(QStringLiteral("   |   ")));

  auto span_pct = [](const ScreenReading& s, double height_units) -> std::optional<double> {
    if (!s.present || height_units <= 0) return std::nullopt;
    const QJsonValue w = s.before_json.value(QStringLiteral("width_units"));
    const QJsonValue d = s.before_json.value(QStringLiteral("depth_units"));
    const double units = w.isDouble() ? w.toDouble() : (d.isDouble() ? d.toDouble() : 0);
    if (units <= 0) return std::nullopt;
    return 100.0 * units / height_units;
  };

  QStringList honest;
  const Subject* sub = current_subject();
  if (sub) {
    std::vector<AssetTag> tags;
    if (concept_ >= 0 && concept_ < sub->concepts.size()) {
      tags.push_back({sub->id.toStdString(), sub->concepts[concept_].form.toStdString(),
                      pane2d_->side() ? "side" : "front"});
    }
    if (model_ >= 0 && model_ < sub->models.size()) {
      tags.push_back({sub->id.toStdString() + "-model", "base", "front"});
    }
    const std::string banner = ranking_banner(tags);
    if (!banner.empty()) honest << QString::fromStdString(banner);

    const double h2 = pane2d_->hasImage() ? pane2d_->frameHeightPx() : 0;
    const auto w2 = span_pct(r2.bands[1], h2);
    const auto w3 = r3.bands[1].present ? pane3d_->waistPercentH() : std::nullopt;
    const auto drop = disclose_dropouts(
        {{"2d", w2, w2 ? "" : "no 2D waist span"}, {"3d", w3, w3 ? "" : "no 3D waist span"}});
    if (!drop.dropped.empty()) {
      honest << QStringLiteral("dropped: %1").arg(QString::fromStdString(drop.dropped.front()));
    }

    SplitScores scores;
    if (w2 && w3) {
      scores.shape = std::abs(*w2 - *w3) / 100.0;
      const double nudge = h2 > 0 ? 1.0 / h2 : 0.01;
      const FlipResult flip = flip_test(*w2, *w3, nudge * 100.0);
      honest << (flip.tie ? QStringLiteral("flip test: tie")
                          : QStringLiteral("flip test: %1").arg(QString::fromStdString(flip.winner)));
    } else {
      honest << QStringLiteral("flip test: not measured");
    }
    honest << QString::fromStdString(generated_verdict(scores));

    const bool heels = heels_ && heels_->isChecked();
    ProportionInput pin;
    if (pane3d_->hasModel()) pin.height = pane3d_->modelHeight();
    else if (h2 > 0) pin.height = h2;
    if (const auto head = pane3d_->measuredHeadHeight()) pin.head = *head;
    if (heel_offset_) pin.heel_offset = *heel_offset_;
    if (pin.head > 0 && pin.height > 0) {
      if (!heels && !heel_offset_) {
        honest << QStringLiteral("heels off: no stored heel offset");
      } else {
        const ProportionReadout pr = proportion_readout(pin, heels);
        if (pr.head_units) {
          honest << QStringLiteral("%1 head units%2")
                        .arg(*pr.head_units, 0, 'f', 2)
                        .arg(heels ? QString() : QStringLiteral(" (heels off)"));
        }
      }
    } else {
      honest << QStringLiteral("head units: no measured head height");
    }

    if (r3.available) {
      honest << (pane3d_->cameraLocked() ? QStringLiteral("measurement camera locked")
                                         : QStringLiteral("measurement camera off preset: mm and %H blank"));
    }
    if (r2.available) {
      honest << QStringLiteral("2D plate: single outline unless a mask is present");
    }
    std::optional<double> model_cm;
    if (r3.available && pane3d_->scaleBasis() == ScaleBasis::ModelMetres) {
      model_cm = pane3d_->modelHeight() * 100.0;
    }
    if (sub->targets.height_cm || model_cm || sub->lineup_height_cm) {
      honest << QString::fromStdString(
          height_difference_text(sub->targets.height_cm, model_cm, sub->lineup_height_cm));
    }
    if (sub->models.size() >= 2) {
      if (maker_score_a_ && maker_score_b_) {
        MakerReading a{sub->id.toStdString(), sub->models[0].maker.toStdString(), "base", "front",
                       *maker_score_a_};
        MakerReading b{sub->id.toStdString(), sub->models[1].maker.toStdString(), "base", "front",
                       *maker_score_b_};
        const MakerCompare cmp = compare_makers(a, b, 0.5);
        honest << QStringLiteral("maker compare: %1").arg(QString::fromStdString(cmp.verdict));
      } else {
        honest << QStringLiteral("maker compare: not measured");
      }
    }
  }
  honest_->setText(honest.isEmpty() ? QStringLiteral("Honest numbers: pick a subject.")
                                    : honest.join(QStringLiteral(" · ")));
  refresh_m3();
  refresh_m4();

  // A15: each band is tinted from that band's own measured 2D and 3D span. No invented
  // card centimetre target. A band with no measurement stays untinted.
  if (readings_) {
    const double h2 = pane2d_->hasImage() ? pane2d_->frameHeightPx() : 0;
    const double h3 = pane3d_->hasModel() ? pane3d_->modelHeight() : 0;
    for (int row = 0; row < 3; ++row) {
      const auto s2 = span_pct(r2.bands[static_cast<std::size_t>(row)], h2);
      const auto s3 = span_pct(r3.bands[static_cast<std::size_t>(row)], h3);
      auto tint = [&](int col, const QString& confidence) {
        QTableWidgetItem* cell = readings_->item(row, col);
        if (!cell) return;
        if (!s2 || !s3) {
          cell->setBackground(QColor(0, 0, 0, 0));
          return;
        }
        const Confidence conf = confidence == QStringLiteral("good") ? Confidence::Good : Confidence::Low;
        const Corridor c = tolerance_corridor(*s2 / 100.0, *s3 / 100.0, kDefaultToleranceH, conf);
        if (c == Corridor::Within) cell->setBackground(QColor(0x2a, 0x5a, 0x32, 90));
        else if (c == Corridor::Borderline) cell->setBackground(QColor(0x6a, 0x52, 0x18, 90));
        else if (c == Corridor::Drift) cell->setBackground(QColor(0x6a, 0x28, 0x28, 90));
        else cell->setBackground(QColor(0x40, 0x40, 0x40, 90));
      };
      tint(1, r2.bands[static_cast<std::size_t>(row)].confidence);
      tint(2, r3.bands[static_cast<std::size_t>(row)].confidence);
    }
  }

  // A17: bench error beside the 2D waist number when the bench has a front waist row.
  if (readings_ && pane3d_->hasModel()) {
    if (const auto err = pane3d_->benchFrontWaistError()) {
      if (QTableWidgetItem* cell = readings_->item(1, 1)) {
        cell->setText(cell->text() + QStringLiteral("  bench ±%1 u").arg(std::abs(*err), 0, 'f', 3));
      }
    }
  }
}

void FigureLabWidget::update_empty_states() {
  const Subject* s = current_subject();
  if (!s) {
    empty2d_->setText(art_mode_ ? tr("Select a character to measure a concept lock.") :
                                  tr("Pick a subject on the left."));
    empty3d_->setText(QStringLiteral("Pick a subject on the left."));
  } else {
    if (s->concepts.isEmpty()) {
      empty2d_->setText(QStringLiteral("%1 has no locked concept art on the card.").arg(s->name));
    }
    if (s->models.isEmpty()) {
      empty3d_->setText(QStringLiteral("%1 has no model under game/art/models/characters/%2/.")
                            .arg(s->name, s->id));
    }
  }
  stack2d_->setCurrentWidget(pane2d_->hasImage() ? pane2d_->widget() : static_cast<QWidget*>(empty2d_));
  stack3d_->setCurrentWidget(pane3d_->hasModel() ? pane3d_->widget() : static_cast<QWidget*>(empty3d_));
  bool has_parts = false;
  if (s) {
    for (const ModelRef& m : s->models) {
      if (m.file.endsWith(QStringLiteral("_parts.glb"))) has_parts = true;
    }
  }
  if (parts_) parts_->setEnabled(has_parts);
  concept_box_->setEnabled(s && !s->concepts.isEmpty());
  side_box_->setEnabled(pane2d_->hasImage());
  fit_edges_->setEnabled(pane2d_->hasImage());
  model_box_->setEnabled(s && !s->models.isEmpty());
  view_box_->setEnabled(pane3d_->hasModel());
  turntable_->setEnabled(pane3d_->hasModel());
  // Default the proposal's readings to the view that has something.
  if (!pane2d_->hasImage() && pane3d_->hasModel()) source_box_->setCurrentIndex(1);
  if (pane2d_->hasImage() && !pane3d_->hasModel()) source_box_->setCurrentIndex(0);
}

bool FigureLabWidget::showing_canvas() const { return stack2d_->currentWidget() == pane2d_->widget(); }
bool FigureLabWidget::showing_model() const { return stack3d_->currentWidget() == pane3d_->widget(); }

void FigureLabWidget::refresh_m3() {
  if (!m3_) return;
  M3Live live;
  live.id = current_id();
  if (const Subject* s = current_subject()) live.targets = s->targets;
  live.profile = shared_;
  live.read2d = pane2d_ ? pane2d_->readings() : ViewReadings{};
  live.read3d = pane3d_ ? pane3d_->readings() : ViewReadings{};
  live.concept_image = pane2d_ ? pane2d_->sourceImage() : QImage();
  live.preview = pane2d_ ? pane2d_->previewImage() : QImage();
  if (pane3d_ && pane3d_->hasModel()) {
    live.model = pane3d_->renderImage(QSize(180, 260));
    live.model_height = pane3d_->modelHeight();
    for (int i = 0; i < 5; ++i) {
      const int keep = pane3d_->viewIndex();
      pane3d_->setViewIndex(i);
      live.turnaround.push_back(pane3d_->renderImage(QSize(90, 130)));
      pane3d_->setViewIndex(keep);
    }
  }
  for (const Subject& s : subjects_) live.subjects.push_back(s);
  live.station = lineup_station_;
  live.has_side = pane2d_ && pane2d_->side();
  live.parts_mesh = parts_ && parts_->isEnabled();
  live.pose2d = pane2d_ && pane2d_->side() ? QStringLiteral("side") : QStringLiteral("front");
  if (const Subject* s = current_subject(); s && concept_ >= 0 && concept_ < s->concepts.size()) {
    live.form = s->concepts[concept_].form;
  }
  m3_->setLive(live);
}

void FigureLabWidget::refresh_m4() {
  if (!m4_) return;
  M4Live live;
  live.id = current_id();
  if (const Subject* s = current_subject()) live.targets = s->targets;
  live.profile = shared_;
  live.read2d = pane2d_ ? pane2d_->readings() : ViewReadings{};
  live.read3d = pane3d_ ? pane3d_->readings() : ViewReadings{};
  live.concept_image = pane2d_ ? pane2d_->sourceImage() : QImage();
  live.preview = pane2d_ ? pane2d_->previewImage() : QImage();
  live.has_model = pane3d_ && pane3d_->hasModel();
  if (live.has_model) {
    live.model = pane3d_->renderImage(QSize(180, 260));
    live.model_height = pane3d_->modelHeight();
    for (int i = 0; i < 5; ++i) {
      const int keep = pane3d_->viewIndex();
      pane3d_->setViewIndex(i);
      live.turnaround.push_back(pane3d_->renderImage(QSize(90, 130)));
      pane3d_->setViewIndex(keep);
    }
  }
  for (const Subject& s : subjects_) live.subjects.push_back(s);
  live.has_side = pane2d_ && pane2d_->side();
  live.line_layer = false;
  live.pose2d = pane2d_ && pane2d_->side() ? QStringLiteral("side") : QStringLiteral("front");
  if (const Subject* s = current_subject(); s && concept_ >= 0 && concept_ < s->concepts.size()) {
    live.form = s->concepts[concept_].form;
  }
  live.empty_x = m4_->live().empty_x;
  live.empty_y = m4_->live().empty_y;
  m4_->setLive(live);
}

void FigureLabWidget::apply_m4_profile(FigureProfile profile) { apply_m3_profile(profile); }

void FigureLabWidget::apply_m3_profile(FigureProfile profile) {
  if (!height_) return;
  syncing_ = true;
  height_->setValue(ticks(profile.height_scale));
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    width_[i]->setValue(ticks(profile.band(b).width));
    depth_[i]->setValue(ticks(profile.band(b).depth));
  }
  syncing_ = false;
  push_profile();
}

void FigureLabWidget::keyPressEvent(QKeyEvent* event) {
  if (m3_ && event->key() >= Qt::Key_1 && event->key() <= Qt::Key_4) {
    const int slot = event->key() - Qt::Key_1;
    if (event->modifiers() & Qt::ShiftModifier) m3_->recall(slot);
    else m3_->stash(slot);
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void FigureLabWidget::set_status(const QString& text) {
  status_->setText(text);
  if (status_callback_) status_callback_(("Figure Lab: " + text).toStdString());
}

// ---- screen ----------------------------------------------------------------------------------

FigureLabScreen::FigureLabScreen(QWidget* parent) : widget_(new FigureLabWidget(parent)) {}

rp::dashboard::ScreenDescriptor FigureLabScreen::descriptor() const {
  return {"figure_lab", "Figure Lab", "Command & Telemetry",
          "Measure concept art and character models against the cards; preview proportions"};
}

void FigureLabScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
  widget_->set_status_callback(ctx.set_status);
}

void FigureLabScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  QString id;
  if (const auto it = request.params.find("id"); it != request.params.end()) {
    id = QString::fromStdString(it->second);
  }
  if (!id.isEmpty()) widget_->show_studio();
  // reload() answers later: the id waits in the widget until the list is filled.
  if (!widget_->subjects_loaded()) {
    if (!id.isEmpty()) widget_->request_subject(id);
    widget_->reload();
  } else if (!id.isEmpty()) {
    widget_->request_subject(id);
  }
}

std::vector<rp::dashboard::ScreenCommand> FigureLabScreen::commands() {
  return {
      {"figure_lab.reload", "Figure Lab: reload the subjects", "Figure Lab", "F5",
       "figure lab reload subjects cards", [this]() { widget_->reload(); }},
      {"figure_lab.studio", "Figure Lab: show the studio", "Figure Lab", "Ctrl+1",
       "figure lab studio sliders measure", [this]() { widget_->show_studio(); }},
      {"figure_lab.traitmap", "Figure Lab: show the trait map", "Figure Lab", "Ctrl+2",
       "figure lab trait map grid gaps", [this]() { widget_->show_traitmap(); }},
      {"figure_lab.sketch_check", "Figure Lab: show sketch proportion check", "Figure Lab", "Ctrl+3",
       "figure lab sketch proportion check landmarks manual",
       [this]() { widget_->show_sketch_check(); }},
      {"figure_lab.reset", "Figure Lab: reset proportions", "Figure Lab", "",
       "figure lab reset sliders profile", [this]() { widget_->reset_profile(); }},
      {"figure_lab.save", "Figure Lab: save as proposal", "Figure Lab", "",
       "figure lab proposal save draft", [this]() { widget_->save_proposal(); }},
  };
}

std::vector<rp::dashboard::ShortcutHint> FigureLabScreen::shortcuts() const {
  return {
      {"Ctrl+1 / Ctrl+2", "Studio / trait map", "Figure Lab"},
      {"F / O / G / A", "Canvas: fit, overlay, ghost, auto-fit edges", "2D canvas"},
      {"Wheel, drag", "Canvas: zoom, pan, move a line or handle", "2D canvas"},
  };
}

}  // namespace rp::dashboard::figure_lab
