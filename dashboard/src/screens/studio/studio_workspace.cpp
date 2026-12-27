#include "screens/studio/studio_workspace.hpp"

#include <QComboBox>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTabBar>
#include <QVBoxLayout>
#include <algorithm>

#include "screens/cast/cast_screen.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/studio/art_lineup.hpp"
#include "screens/studio/model_lineup.hpp"
#include "screens/studio/model_editor.hpp"
#include "screens/studio/studio_screen.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;

StudioWorkspace::StudioWorkspace(QWidget* parent) : QWidget(parent) {
  setObjectName("studioWorkspace");
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, nullptr, {"space_md", "space_sm"});
  auto* top = new QHBoxLayout;
  auto* title = new QLabel(tr("Art & 3D Studio"), this);
  QFont font = title->font();
  font.setBold(true);
  title->setFont(font);
  top->addWidget(title);
  picker_ = new QComboBox(this);
  picker_->setObjectName("studioSubject");
  picker_->setAccessibleName(tr("Character"));
  picker_->setEditable(true);
  picker_->setInsertPolicy(QComboBox::NoInsert);
  picker_->setMinimumContentsLength(12);
  picker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  picker_->lineEdit()->setPlaceholderText(tr("Find a character…"));
  picker_->completer()->setFilterMode(Qt::MatchContains);
  picker_->completer()->setCaseSensitivity(Qt::CaseInsensitive);
  top->addWidget(picker_, 1);
  target_ = new QLabel(this);
  top->addWidget(target_);
  auto* add = new QPushButton(tr("Add to lineup"), this);
  add->setObjectName("studioAddMember");
  top->addWidget(add);
  auto* reload = new QPushButton(tr("Reload"), this);
  top->addWidget(reload);
  root->addLayout(top);
  tabs_ = new QTabBar(this);
  tabs_->setObjectName("studioPages");
  tabs_->setExpanding(false);
  tabs_->setDrawBase(false);
  for (const auto& text : {tr("Measure 2D"), tr("Lineup"), tr("Asset boards"), tr("Cast"),
                           tr("Figure Lab"), tr("3D lineup"), tr("Edit 3D")}) {
    const int page = tabs_->addTab(text);
    const auto key = QKeySequence(QStringLiteral("Alt+%1").arg(page + 1));
    tabs_->setTabToolTip(page, text + "  ·  " + key.toString());
    auto* shortcut = new QShortcut(key, this);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut, &QShortcut::activated, this, [this, page] { tabs_->setCurrentIndex(page); });
  }
  root->addWidget(tabs_);
  auto* tools = new QWidget(this);
  auto* rail = new QHBoxLayout(tools);
  rail->setContentsMargins(0, 0, 0, 0);
  rail->addWidget(new QLabel(tr("Height line"), tools));
  reference_ = new QComboBox(tools);
  reference_->setObjectName("studioReference");
  reference_->setAccessibleName(tr("Cast height reference"));
  reference_->setMinimumContentsLength(14);
  reference_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  rail->addWidget(reference_, 1);
  rail->addWidget(new QLabel(tr("2D tolerance"), tools));
  tolerance_ = new QDoubleSpinBox(tools);
  tolerance_->setObjectName("studioTolerance");
  tolerance_->setAccessibleName(tr("2D tolerance in percent of height"));
  tolerance_->setRange(0.5, 10.0);
  tolerance_->setDecimals(1);
  tolerance_->setSingleStep(0.5);
  tolerance_->setValue(3.0);
  tolerance_->setPrefix(QStringLiteral("±"));
  tolerance_->setSuffix(QStringLiteral("%"));
  rail->addWidget(tolerance_);
  root->addWidget(tools);

  stack_ = new QStackedWidget(this);
  stack_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  root->addWidget(stack_, 1);
  lab_ = new fl::FigureLabWidget(stack_);
  lineup_ = new ArtLineup(lab_, stack_);
  models_ = new ModelLineup(lab_, stack_);
  editor_ = new ModelEditor(lab_, models_, stack_);
  boards_ = new StudioWidget(stack_);
  cast_ = new cast::CastWidget(stack_);
  stack_->addWidget(lab_);
  stack_->addWidget(lineup_);
  stack_->addWidget(boards_);
  stack_->addWidget(cast_);
  stack_->addWidget(models_);
  stack_->addWidget(editor_);
  lab_->set_art_mode(true);
  connect(tabs_, &QTabBar::currentChanged, this, [this, tools](int page) {
    tools->setVisible(page == Measure || page == Lineup);
    changePage(page);
  });
  connect(picker_, &QComboBox::currentIndexChanged, this, [this](int i) {
    if (i >= 0) pick(picker_->itemData(i).toString());
  });
  connect(picker_->lineEdit(), &QLineEdit::editingFinished, this, [this] {
    picker_->setCurrentIndex(picker_->findData(lab_->current_id()));
    picker_->setEditText(picker_->itemText(picker_->currentIndex()));
  });
  connect(reference_, &QComboBox::currentIndexChanged, this, &StudioWorkspace::updateReference);
  connect(tolerance_, &QDoubleSpinBox::valueChanged, this, &StudioWorkspace::updateReference);
  connect(reload, &QPushButton::clicked, this, [this] {
    lab_->flush_landmarks();
    lab_->reload();
    if (tabs_->currentIndex() == Boards) boards_->refresh_all();
    if (tabs_->currentIndex() == Cast) cast_->reload();
  });
  connect(add, &QPushButton::clicked, this, [this] {
    if (tabs_->currentIndex() == Edit) {
      open(Models);
      models_->follow(lab_->current_id());
      return;
    }
    if (tabs_->currentIndex() == Models) {
      models_->follow(lab_->current_id());
      return;
    }
    lineup_->include({lab_->current_id()});
    open(Lineup);
  });
  connect(lab_, &fl::FigureLabWidget::subjectsChanged, this, &StudioWorkspace::populate);
  connect(lab_, &fl::FigureLabWidget::subjectChanged, this, &StudioWorkspace::selected);
  connect(models_, &ModelLineup::inspect, this, &StudioWorkspace::pick);
  connect(editor_, &ModelEditor::calibrate, this, [this](const QString& id, int variant) {
    open(Models);
    models_->calibrate(id, variant);
  });
  connect(editor_, &ModelEditor::cardSaved, lab_, &fl::FigureLabWidget::reload);
  connect(lineup_, &ArtLineup::inspect, this, [this](const QString& id, int index, bool side) {
    open(Measure);
    pick(id);
    lab_->set_side(side);
    lab_->choose_concept(index);
  });
  connect(cast_, &cast::CastWidget::character_selected, this, [this](const QString& id) {
    pick(id.section('/', 0, 0));
  });
  connect(cast_, &cast::CastWidget::figure_requested, this, [this](const QString& id) {
    pick(id);
    open(Measure);
  });
  connect(cast_, &cast::CastWidget::studio_filter_requested, this, [this](const QStringList& ids) {
    if (ids.isEmpty()) return;
    pick(ids.front());
    lineup_->include(ids, true);
    open(Lineup);
  });
  connect(boards_, &StudioWidget::asset_selected, this, [this](const QString& asset) {
    // Prefer the longest complete id when one character's id prefixes another.
    QString match;
    for (const auto& s : lab_->subjects()) {
      if (s.id.size() > match.size() &&
          (asset == s.id || asset.startsWith(s.id + "_") || asset.startsWith(s.id + "-")))
        match = s.id;
    }
    if (!match.isEmpty()) {
      const QScopedValueRollback<bool> guard(from_board_, true);
      boards_->adopt_subject(match);
      pick(match);
    }
  });
}

void StudioWorkspace::attach(const ScreenContext& ctx) {
  if (ctx.api) {
    editor_->setTransport([this, api = ctx.api](const ApiRequest& request, ApiCallback callback) {
      api->send(request, editor_, std::move(callback));
    });
  }
  lab_->set_api(ctx.api);
  lab_->set_status_callback(ctx.set_status);
  cast_->set_api(ctx.api);
  cast_->set_status_callback(ctx.set_status);
  boards_->set_api_client(ctx.api);
  connect(boards_, &StudioWidget::status_message, this, [status = ctx.set_status](const QString& msg) {
    if (status) status(msg.toStdString());
  });
}

void StudioWorkspace::activate(const NavigationRequest& request) {
  // Keep the board and workflow requests on the authenticated screen lifecycle.
  if (!boards_loaded_) {
    boards_loaded_ = true;
    boards_->refresh_all();
  }
  const auto param = [&request](const char* key) {
    auto it = request.params.find(key);
    return it == request.params.end() ? QString() : QString::fromStdString(it->second);
  };
  const bool safe = common::LayoutStore::load_filter_bool("atlas", "safe_share", false);
  const bool changed = safe_ != safe;
  safe_ = safe;
  if (changed) {
    lab_->flush_landmarks();
    lab_->pane2d()->clearImage();
    lineup_->resetImages();
  }
  pending_ = param("ids").split(',', Qt::SkipEmptyParts);
  pending_models_.clear();
  auto id = param("id");
  if (id.isEmpty()) id = param("who");
  if (id.isEmpty() && !pending_.isEmpty()) id = pending_.front();
  const auto view = param("tab");
  if (view == "models") {
    pending_models_.swap(pending_);
    if (pending_models_.isEmpty() && !id.isEmpty()) pending_models_ << id;
  }
  if (!id.isEmpty()) pick(id);
  if (!lab_->subjects_loaded() || changed) lab_->reload();
  else if (!pending_.isEmpty()) {
    lineup_->include(pending_, true);
    pending_.clear();
  }
  if (view == "edit") open(Edit);
  else if (view == "models") open(Models);
  else if (view == "lineup" || (!param("ids").isEmpty() && view.isEmpty())) open(Lineup);
  else if (view == "boards") open(Boards);
  else if (view == "cast") open(Cast);
  else if (view == "figure_lab" || view == "compare") open(Compare);
  else if (view == "measure" || !id.isEmpty()) open(Measure);
}

void StudioWorkspace::deactivate() { lab_->flush_landmarks(); }

void StudioWorkspace::open(Page page) {
  if (page == tabs_->currentIndex()) {
    if (page == Lineup) lineup_->activate();
    if (page == Models && lab_->subjects_loaded()) {
      models_->activate(pending_models_);
      pending_models_.clear();
    }
    return;
  }
  tabs_->setCurrentIndex(page);
}

void StudioWorkspace::changePage(int index) {
  lab_->flush_landmarks();
  if (index == Measure || index == Compare) {
    lab_->set_art_mode(index == Measure);
    stack_->setCurrentWidget(lab_);
  } else if (index == Lineup) {
    stack_->setCurrentWidget(lineup_);
    lineup_->activate();
  } else if (index == Models) {
    lab_->set_art_mode(true);
    stack_->setCurrentWidget(models_);
    if (lab_->subjects_loaded()) open(Models);
  } else if (index == Edit) {
    lab_->set_art_mode(true);
    stack_->setCurrentWidget(editor_);
    editor_->activate();
  } else if (index == Boards) {
    stack_->setCurrentWidget(boards_);
  } else if (index == Cast) {
    stack_->setCurrentWidget(cast_);
    if (!cast_loaded_) cast_->reload();
    cast_loaded_ = true;
    cast_->apply_lab_selection(lab_->current_id());
  }
}

void StudioWorkspace::populate() {
  const QSignalBlocker picker_block(picker_);
  const QSignalBlocker ref_block(reference_);
  const auto pinned = reference_->currentData();
  picker_->clear();
  reference_->clear();
  reference_->addItem(tr("Selected character"), QStringLiteral("@current"));
  reference_->addItem(tr("Off"), QStringLiteral("@off"));
  for (const auto& s : lab_->subjects()) {
    picker_->addItem(s.name, s.id);
    if (s.targets.height_cm) reference_->addItem(s.name + "  ·  " + fl::height_text(s.targets), s.id);
  }
  reference_->setCurrentIndex(std::max(0, reference_->findData(pinned)));
  lineup_->populate();
  models_->populate();
  if (!pending_.isEmpty()) {
    lineup_->include(pending_, true);
    pending_.clear();
  }
  if (!lab_->current_subject() && !lab_->subjects().isEmpty()) {
    const auto& subjects = lab_->subjects();
    auto first = std::find_if(subjects.begin(), subjects.end(), [](const auto& s) {
      return !s.concepts.isEmpty();
    });
    pick(first == subjects.end() ? subjects.first().id : first->id);
  }
  if (tabs_->currentIndex() == Edit) editor_->activate(true);
  selected(lab_->current_id());
  if (tabs_->currentIndex() == Lineup) lineup_->activate();
  if (tabs_->currentIndex() == Models) open(Models);
}

void StudioWorkspace::pick(const QString& id) {
  if (!id.isEmpty() && id != lab_->current_id()) lab_->request_subject(id);
}

void StudioWorkspace::selected(const QString& id) {
  const QSignalBlocker block(picker_);
  picker_->setCurrentIndex(picker_->findData(id));
  const auto* subject = lab_->current_subject();
  target_->setText(subject ? tr("%1   ·   %2 locks").arg(fl::height_text(subject->targets))
                                .arg(subject->concepts.size()) : QString());
  if (!from_board_) boards_->set_subject(id);
  if (tabs_->currentIndex() == Models) models_->follow(id);
  if (tabs_->currentIndex() == Edit) editor_->activate();
  if (tabs_->currentIndex() == Cast && cast_->selected_id().section('/', 0, 0) != id)
    cast_->apply_lab_selection(id);
  updateReference();
}

void StudioWorkspace::updateReference() {
  const auto key = reference_->currentData().toString();
  const auto id = key == "@current" ? lab_->current_id() : key;
  double height = 0;
  for (const auto& s : lab_->subjects())
    if (s.id == id) height = s.targets.height_cm.value_or(0.);
  const double tolerance = tolerance_->value() / 100.;
  lab_->set_art_reference(height, tolerance);
  lineup_->setReference(height, tolerance);
}
}  // namespace rp::dashboard::studio
