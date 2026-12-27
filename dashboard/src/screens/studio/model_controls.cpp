#include "screens/studio/model_lineup.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>

#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
QSpinBox* millimetres(QWidget* parent, const char* name, int maximum) {
  auto* box = new QSpinBox(parent);
  box->setObjectName(name);
  box->setRange(0, maximum);
  box->setSingleStep(1);
  box->setKeyboardTracking(false);
  box->setSuffix(QObject::tr(" mm"));
  return box;
}

QComboBox* picker(QWidget* parent, const char* name, const QString& accessible) {
  auto* box = new QComboBox(parent);
  box->setObjectName(name);
  box->setAccessibleName(accessible);
  box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  return box;
}
}  // namespace

ModelLineup::ModelLineup(fl::FigureLabWidget* lab, QWidget* parent) : QWidget(parent), lab_(lab) {
  setObjectName("studioModelLineup");
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  buildControls();
  buildViewer();
  updateCamera();
  refresh();
}

void ModelLineup::buildControls() {
  auto* scroll = new QScrollArea(this);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  scroll->setMinimumWidth(247);
  scroll->setMaximumWidth(295);
  auto* rail = new QWidget;
  auto* column = new QVBoxLayout(rail);
  ui::theme_gaps(rail, column, nullptr, {"3", "3", "space_sm", "3"});
  auto* search = new QLineEdit(rail);
  search->setPlaceholderText(tr("Find models…"));
  search->setClearButtonEnabled(true);
  column->addWidget(search);
  list_ = new QListWidget(rail);
  list_->setObjectName("modelRoster");
  list_->setAccessibleName(tr("Characters with models"));
  list_->setMinimumHeight(98);
  column->addWidget(list_, 1);
  auto* buttons = new QHBoxLayout;
  auto* all = new QPushButton(tr("Full cast"), rail);
  all->setObjectName("modelAll");
  auto* clear = new QPushButton(tr("Clear"), rail);
  clear->setObjectName("modelClear");
  buttons->addWidget(all);
  buttons->addWidget(clear);
  column->addLayout(buttons);
  status_ = new QLabel(rail);
  status_->setObjectName("modelStatus");
  status_->setWordWrap(true);
  status_->setTextFormat(Qt::PlainText);
  column->addWidget(status_);
  variant_ = picker(rail, "modelVariant", tr("Model version"));
  column->addWidget(variant_);

  editor_ = new QWidget(rail);
  auto* form = new QFormLayout(editor_);
  form->setContentsMargins(0, 0, 0, 0);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  headwear_ = millimetres(editor_, "modelHeadwear", 2000);
  headwear_->setToolTip(tr("Exclude headwear, hair or a cap above the crown."));
  heel_ = millimetres(editor_, "modelHeel", 1000);
  heel_->setToolTip(tr("Exclude the distance from the bottom of the shoe to the barefoot floor."));
  form->addRow(tr("Headwear"), headwear_);
  form->addRow(tr("Heel lift"), heel_);
  metres_ = new QCheckBox(tr("I verified file units are metres"), editor_);
  metres_->setObjectName("modelMetres");
  metres_->setToolTip(tr("Override card calibration only for a file with known metric units."));
  form->addRow(metres_);
  confirm_ = new QCheckBox(tr("Crown and floor checked"), editor_);
  confirm_->setObjectName("modelConfirm");
  form->addRow(confirm_);
  station_ = picker(editor_, "modelStation", tr("Station to place"));
  for (int s = 0; s < fl::kStations; ++s)
    station_->addItem(tr(fl::station_name(fl::Station(s))), s);
  station_->setCurrentIndex(station_->findData(int(fl::Station::Bust)));
  form->addRow(tr("Station"), station_);
  mark_ = millimetres(editor_, "modelMark", 20000);
  mark_->setSpecialValueText(tr("Unset"));
  form->addRow(tr("Above floor"), mark_);
  auto* actions = new QHBoxLayout;
  auto* placeMark = new QPushButton(tr("Set line"), editor_);
  placeMark->setObjectName("modelSetLine");
  auto* reset = new QPushButton(tr("Reset line"), editor_);
  reset->setObjectName("modelResetLine");
  actions->addWidget(placeMark);
  actions->addWidget(reset);
  form->addRow(actions);
  hint_ = new QLabel(editor_);
  hint_->setWordWrap(true);
  hint_->setObjectName("modelStationHint");
  form->addRow(hint_);
  column->addWidget(editor_);
  scroll->setWidget(rail);
  layout()->addWidget(scroll);

  connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
    for (int i = 0; i < list_->count(); ++i)
      list_->item(i)->setHidden(!list_->item(i)->text().contains(text, Qt::CaseInsensitive));
  });
  connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
    if (item->checkState() == Qt::Checked) current_ = item->data(Qt::UserRole).toString();
    rebuild();
    if (!current_.isEmpty()) emit inspect(current_);
  });
  connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    if (item->checkState() != Qt::Checked) return;
    const auto id = item->data(Qt::UserRole).toString();
    select(id);
    stage_->centreOn(id);
    emit inspect(id);
  });
  connect(all, &QPushButton::clicked, this, [this] {
    auto ids = members_.keys();
    if (ids.removeOne(current_)) ids.prepend(current_);
    include(ids, true);
  });
  connect(clear, &QPushButton::clicked, this, [this] { include({}, true); });
  connect(variant_, &QComboBox::currentIndexChanged, this, &ModelLineup::changeVariant);
  const auto recalibrate = [this] {
    auto row = current();
    if (!row) return;
    auto& marks = row->pose.marks;
    marks.headwear = headwear_->value();
    marks.heel = heel_->value();
    marks.file_metres = metres_->isChecked();
    marks.confirmed = false;
    // Marks expressed above the floor belong to the old ruler.
    marks.height = {};
    measure(row);
  };
  connect(headwear_, &QSpinBox::valueChanged, this, recalibrate);
  connect(heel_, &QSpinBox::valueChanged, this, recalibrate);
  connect(metres_, &QCheckBox::toggled, this, recalibrate);
  connect(confirm_, &QCheckBox::toggled, this, [this](bool on) {
    if (auto row = current()) {
      row->pose.marks.confirmed = on;
      measure(row);
    }
  });
  connect(station_, &QComboBox::currentIndexChanged, this, [this, placeMark] {
    const bool bound = station() == fl::Station::Crown || station() == fl::Station::Floor;
    placeMark->setEnabled(!bound);
    mark_->setEnabled(!bound);
    updateCamera();
    refreshEditor();
    stage_->centreOn(current_);
    for (int r = 0; r < table_->rowCount(); ++r) {
      if (table_->verticalHeaderItem(r)->data(Qt::UserRole).toInt() != int(station())) continue;
      const int col = order_.indexOf(current_);
      if (col >= 0) table_->scrollToItem(table_->item(r, col), QAbstractItemView::PositionAtTop);
      break;
    }
  });
  connect(placeMark, &QPushButton::clicked, this, [this] { place(current_, mark_->value()); });
  connect(reset, &QPushButton::clicked, this, [this] {
    if (auto row = current()) {
      if (station() == fl::Station::Crown) return headwear_->setValue(0);
      if (station() == fl::Station::Floor) return heel_->setValue(0);
      row->pose.marks.height[int(station())].reset();
      measure(row);
    }
  });
}

void ModelLineup::buildViewer() {
  auto* pane = new QWidget(this);
  auto* right = new QVBoxLayout(pane);
  right->setContentsMargins(0, 0, 0, 0);
  auto* camera = new QHBoxLayout;
  view_ = picker(pane, "modelCamera", tr("Orthographic camera"));
  for (auto pair : {std::pair{tr("Front"), 0}, {tr("Side"), 90}, {tr("Back"), 180},
                    {tr("¾ Left"), 45}, {tr("¾ Right"), -45}}) view_->addItem(pair.first, pair.second);
  yaw_ = new QSpinBox(pane);
  yaw_->setObjectName("modelYaw");
  yaw_->setAccessibleName(tr("Synchronized yaw"));
  yaw_->setRange(-180, 180);
  yaw_->setSuffix(QStringLiteral("°"));
  yaw_->setWrapping(true);
  zoom_ = picker(pane, "modelZoom", tr("Grid zoom"));
  for (int z : {1, 2, 4, 8, 16, 32, 64}) zoom_->addItem(z == 1 ? tr("Fit") : tr("%1×").arg(z), z);
  overlay_ = picker(pane, "modelOverlay", tr("Compare silhouettes"));
  overlay_->addItems({tr("Side by side"), tr("Contour"), tr("Silhouette"), tr("Before ghost")});
  auto* pin = new QPushButton(tr("Pin before"), pane);
  pin->setObjectName("modelPin");
  pin->setToolTip(tr("Remember the selected model and measurements while you change a version or mask."));
  camera->addWidget(view_, 2);
  camera->addWidget(yaw_);
  camera->addWidget(zoom_, 1);
  camera->addWidget(overlay_, 3);
  camera->addWidget(pin);
  right->addLayout(camera);
  auto* split = new QSplitter(Qt::Vertical, pane);
  split->setChildrenCollapsible(false);
  stage_ = new ModelStage(split);
  auto* panel = new QWidget(split);
  auto* lower = new QVBoxLayout(panel);
  lower->setContentsMargins(0, 0, 0, 0);
  dimensions_ = new QLabel(panel);
  dimensions_->setTextFormat(Qt::PlainText);
  dimensions_->setWordWrap(true);
  dimensions_->setObjectName("modelDimensions");
  lower->addWidget(dimensions_);
  auto* row = new QHBoxLayout;
  auto* referenceLabel = new QLabel(tr("Δ mm vs"), panel);
  row->addWidget(referenceLabel);
  reference_ = picker(panel, "modelReference", tr("Delta reference"));
  row->addWidget(reference_, 1);
  summary_ = new QLabel(panel);
  summary_->setObjectName("modelSummary");
  row->addWidget(summary_);
  lower->addLayout(row);
  table_ = new QTableWidget(panel);
  table_->setObjectName("modelDeltas");
  table_->setAccessibleName(tr("Station dimensions and signed differences in millimetres"));
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setAlternatingRowColors(true);
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  table_->horizontalHeader()->setDefaultSectionSize(155);
  table_->horizontalHeader()->setMinimumSectionSize(130);
  table_->verticalHeader()->setDefaultSectionSize(26);
  table_->verticalHeader()->setSectionsClickable(true);
  table_->setMinimumHeight(97);
  const QStringList labels{tr("height"), tr("width"), tr("depth"), tr("girth")};
  for (int s = 0; s < fl::kStations; ++s) {
    const auto site = fl::Station(s);
    const int count = site == fl::Station::Shoulder ? 2 : fl::has_section(site) ? 4 : 1;
    for (int dim = 0; dim < count; ++dim) {
      auto* label = new QTableWidgetItem(tr(fl::station_name(site)) + " · " + labels[dim]);
      label->setData(Qt::UserRole, s);
      label->setData(Qt::UserRole + 1, dim);
      table_->insertRow(table_->rowCount());
      table_->setVerticalHeaderItem(table_->rowCount() - 1, label);
    }
  }
  lower->addWidget(table_, 1);
  auto* foot = new QLabel(tr("~ estimate or unchecked scale    ·    ⚠ unavailable    ·    Double-click to place a line"), pane);
  foot->setWordWrap(true);
  lower->addWidget(foot);
  split->setSizes({465, 250});
  right->addWidget(split, 1);
  layout()->addWidget(pane);

  connect(view_, &QComboBox::currentIndexChanged, this, [this](int i) {
    if (i >= 0) yaw_->setValue(view_->itemData(i).toInt());
  });
  connect(yaw_, &QSpinBox::valueChanged, this, [this](int yaw) {
    const QSignalBlocker block(view_);
    view_->setCurrentIndex(view_->findData(yaw));
    updateCamera();
  });
  connect(zoom_, &QComboBox::currentIndexChanged, this, &ModelLineup::updateCamera);
  connect(overlay_, &QComboBox::currentIndexChanged, this, [this, referenceLabel](int index) {
    const bool before = index == int(Overlay::Before);
    reference_->setVisible(!before);
    reference_->setEnabled(!before);
    referenceLabel->setText(before ? tr("Δ mm vs pinned model") : tr("Δ mm vs"));
    updateCamera();
    refreshTable();
  });
  connect(reference_, &QComboBox::currentIndexChanged, this, &ModelLineup::refresh);
  connect(pin, &QPushButton::clicked, this, [this] {
    auto m = current();
    if (!m || m->pose.report.mm_per_unit <= 0) return;
    m->before = m->pose;
    overlay_->setCurrentIndex(int(Overlay::Before));
    refresh();
  });
  connect(stage_, &ModelStage::selected, this, [this](const QString& id) {
    select(id);
    emit inspect(id);
  });
  connect(stage_, &ModelStage::marked, this, &ModelLineup::place);
  const auto focus = [this](int index) {
    const auto station = table_->verticalHeaderItem(index)->data(Qt::UserRole);
    const int i = station_->findData(station);
    if (i >= 0) station_->setCurrentIndex(i);
  };
  connect(table_->verticalHeader(), &QHeaderView::sectionClicked, this, focus);
  connect(table_, &QTableWidget::cellClicked, this, [this, focus](int r, int c) {
    const auto id = order_.value(c);
    if (id.isEmpty()) return;
    select(id);
    emit inspect(id);
    focus(r);
    stage_->centreOn(id);
  });
}
}  // namespace rp::dashboard::studio
