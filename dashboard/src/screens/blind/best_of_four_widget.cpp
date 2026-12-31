#include "best_of_four_widget.hpp"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QIntValidator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QShortcut>
#include <QSizePolicy>
#include <QVBoxLayout>

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::blind {

BestOfFourWidget::BestOfFourWidget(QWidget* parent) : QWidget(parent) {
  setFocusPolicy(Qt::ClickFocus);
  build_ui();
}

// The pick keys fire only while focus is inside this widget. Without this, focus stays where it
// was when the tab was opened and a digit is typed into that field instead.
void BestOfFourWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  armed_digit_ = -1;
  setFocus(Qt::OtherFocusReason);
}

void BestOfFourWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  auto* explanation = new QLabel(
      "Choose the best of all four candidates. Slot order is randomized; recipes, seeds and scores stay hidden. "
      "Sheets come from images you have T1-checked in Research > Runs.",
      this);
  explanation->setWordWrap(true);
  layout->addWidget(explanation);

  auto* queue_row = new QHBoxLayout();
  progress_label_ = new QLabel("Picked 0 / 0 sheets", this);
  next_button_ = new QPushButton("Next unpicked sheet", this);
  queue_button_ = new QPushButton("Add sheets from T1-checked runs", this);
  manual_button_ = new QPushButton("Manual sheet…", this);
  manual_button_->setCheckable(true);
  queue_row->addWidget(progress_label_, 1);
  queue_row->addWidget(next_button_);
  queue_row->addWidget(queue_button_);
  queue_row->addWidget(manual_button_);
  layout->addLayout(queue_row);

  auto* top = new QHBoxLayout();
  reviewer_edit_ = new QLineEdit(this);
  reviewer_edit_->setPlaceholderText("name for pick log");
  set_id_edit_ = new QLineEdit(this);
  set_id_edit_->setPlaceholderText("anonymous set id");
  top->addWidget(new QLabel("Reviewer", this));
  top->addWidget(reviewer_edit_);
  top->addWidget(new QLabel("Set", this));
  top->addWidget(set_id_edit_);
  layout->addLayout(top);

  setup_box_ = new QGroupBox("Four T1-checked run images", this);
  auto* setup = new QGridLayout(setup_box_);
  const QStringList headings = {"Run", "Image file", "Recipe", "Seed", "Composite score"};
  for (int column = 0; column < headings.size(); ++column) {
    setup->addWidget(new QLabel(headings[column], setup_box_), 0, column);
  }
  for (int row = 0; row < 4; ++row) {
    auto& editor = editors_[row];
    editor.run = new QLineEdit(setup_box_);
    editor.file = new QLineEdit(setup_box_);
    editor.recipe = new QLineEdit(setup_box_);
    editor.seed = new QLineEdit(setup_box_);
    editor.seed->setValidator(new QIntValidator(0, 2147483647, editor.seed));
    editor.seed->setMaximumWidth(90);
    editor.score = new QDoubleSpinBox(setup_box_);
    editor.score->setRange(-1000.0, 1000.0);
    editor.score->setDecimals(6);
    editor.score->setSingleStep(0.001);
    editor.score->setMaximumWidth(120);
    setup->addWidget(editor.run, row + 1, 0);
    setup->addWidget(editor.file, row + 1, 1);
    setup->addWidget(editor.recipe, row + 1, 2);
    setup->addWidget(editor.seed, row + 1, 3);
    setup->addWidget(editor.score, row + 1, 4);
  }
  create_button_ = new QPushButton("Create randomized blind sheet", setup_box_);
  setup->addWidget(create_button_, 5, 0, 1, 5);
  setup_box_->hide();  // the queue is the normal flow; this form shows recipes while you type them
  layout->addWidget(setup_box_);

  reset_button_ = new QPushButton("Start another sheet", this);
  reset_button_->hide();
  layout->addWidget(reset_button_);

  auto* grid_page = new QWidget(this);
  auto* grid = new QGridLayout(grid_page);
  grid->setContentsMargins(0, 0, 0, 0);
  for (int index = 0; index < 4; ++index) {
    auto* box = new QGroupBox(QString("Candidate %1").arg(index + 1), grid_page);
    auto* column = new QVBoxLayout(box);
    image_labels_[index] = new QLabel("No sheet loaded", box);
    image_labels_[index]->setAlignment(Qt::AlignCenter);
    image_labels_[index]->setMinimumSize(260, 200);
    image_labels_[index]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    pick_buttons_[index] = new QPushButton(QString("Pick %1").arg(index + 1), box);
    pick_buttons_[index]->setEnabled(false);
    column->addWidget(image_labels_[index], 1);
    column->addWidget(pick_buttons_[index]);
    grid->addWidget(box, index / 2, index % 2);
  }
  build_compare(grid_page);

  auto* reject_row = new QHBoxLayout();
  reject_reason_box_ = new QComboBox(this);
  reject_reason_box_->setPlaceholderText("Choose a reason");
  reject_reason_box_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  reject_button_ = new QPushButton("Reject all", this);
  reject_button_->setEnabled(false);
  reject_row->addWidget(new QLabel("Reject-all reason", this));
  reject_row->addWidget(reject_reason_box_);
  reject_row->addWidget(reject_button_);
  layout->addLayout(reject_row);

  status_label_ = new QLabel("Load four candidates to begin.", this);
  status_label_->setWordWrap(true);
  layout->addWidget(status_label_);

  // Offered only after a winning pick is logged, for that sheet. The next sheet does not wait for it.
  reasons_box_ = new QGroupBox(this);
  reasons_box_->setObjectName("fourReasons");
  auto* reasons_layout = new QVBoxLayout(reasons_box_);
  chips_row_ = new QHBoxLayout();
  reasons_layout->addLayout(chips_row_);
  auto* note_row = new QHBoxLayout();
  reasons_note_ = new QLineEdit(reasons_box_);
  reasons_note_->setPlaceholderText("or a short note");
  reasons_note_->setMaxLength(200);
  reasons_save_ = new QPushButton("Save reasons", reasons_box_);
  auto* skip = new QPushButton("Skip", reasons_box_);
  note_row->addWidget(reasons_note_, 1);
  note_row->addWidget(reasons_save_);
  note_row->addWidget(skip);
  reasons_layout->addLayout(note_row);
  reasons_box_->hide();
  layout->addWidget(reasons_box_);
  connect(reasons_note_, &QLineEdit::textChanged, this, [this] { update_save_reasons(); });
  connect(reasons_save_, &QPushButton::clicked, this, &BestOfFourWidget::save_reasons);
  connect(skip, &QPushButton::clicked, this, &BestOfFourWidget::hide_reason_chips);

  // Only a choice made in the list counts; the combo's own first entry is not a reason anyone gave.
  connect(reject_reason_box_, &QComboBox::activated, this, [this] {
    reason_chosen_ = true;
    armed_digit_ = -1;
  });
  for (int digit = 0; digit <= 4; ++digit) {
    auto* shortcut = new QShortcut(QKeySequence(Qt::Key_0 + digit), this);
    shortcut->setObjectName(QString("fourKey%1").arg(digit));
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this, digit] { press_digit(digit); });
  }

  connect(create_button_, &QPushButton::clicked, this, &BestOfFourWidget::create_sheet);
  connect(next_button_, &QPushButton::clicked, this, &BestOfFourWidget::trigger_next);
  connect(queue_button_, &QPushButton::clicked, this, &BestOfFourWidget::trigger_queue);
  connect(manual_button_, &QPushButton::toggled, this, [this](bool on) {
    if (!active_) setup_box_->setVisible(on);
  });
  connect(reset_button_, &QPushButton::clicked, this, [this] {
    active_ = false;
    sheet_ = FourSheet{};
    setup_box_->setVisible(manual_button_->isChecked());
    reset_button_->hide();
    for (int index = 0; index < 4; ++index) {
      image_labels_[index]->clear();
      image_labels_[index]->setText("No sheet loaded");
      pick_buttons_[index]->setEnabled(false);
    }
    reject_button_->setEnabled(false);
    reset_compare();
    status_label_->setText("Load four candidates to begin.");
  });
  for (int index = 0; index < 4; ++index) {
    connect(pick_buttons_[index], &QPushButton::clicked, this,
            [this, index] { submit_pick(index + 1); });
  }
  connect(reject_button_, &QPushButton::clicked, this, [this] { submit_pick(0); });
}

void BestOfFourWidget::build_compare(QWidget* grid_page) {
  auto* bar = new QHBoxLayout();
  view_box_ = new QComboBox(this);
  view_box_->setObjectName("fourViewBox");
  view_box_->addItem("All four", -1);
  view_box_->addItem("Side by side", static_cast<int>(inspect::Mode::Side));
  view_box_->addItem("Blink", static_cast<int>(inspect::Mode::Blink));
  view_box_->addItem("Swipe", static_cast<int>(inspect::Mode::Swipe));
  view_box_->addItem("Difference", static_cast<int>(inspect::Mode::Diff));
  slot_a_box_ = new QComboBox(this);
  slot_a_box_->setObjectName("fourSlotA");
  slot_b_box_ = new QComboBox(this);
  slot_b_box_->setObjectName("fourSlotB");
  for (int slot = 1; slot <= 4; ++slot) {
    slot_a_box_->addItem(QString("Candidate %1").arg(slot), slot);
    slot_b_box_->addItem(QString("Candidate %1").arg(slot), slot);
  }
  bar->addWidget(new QLabel("View", this));
  bar->addWidget(view_box_);
  bar->addWidget(slot_a_box_);
  bar->addWidget(new QLabel("against", this));
  bar->addWidget(slot_b_box_);
  bar->addStretch(1);
  bar->addWidget(new QLabel("Keys: 1 to 4 pick, 0 rejects all (press twice)", this));

  stack_ = new QStackedWidget(this);
  compare_ = new FourCompare(stack_);
  stack_->addWidget(grid_page);
  stack_->addWidget(compare_);
  auto* outer = static_cast<QVBoxLayout*>(layout());
  outer->addLayout(bar);
  outer->addWidget(stack_, 1);

  connect(view_box_, &QComboBox::currentIndexChanged, this, [this] {
    const int mode = view_box_->currentData().toInt();
    slot_a_box_->setEnabled(mode >= 0);
    slot_b_box_->setEnabled(mode >= 0);
    if (mode >= 0) compare_->set_mode(static_cast<inspect::Mode>(mode));
    stack_->setCurrentIndex(mode >= 0 ? 1 : 0);
  });
  const auto pair = [this] {
    compare_->set_pair(slot_a_box_->currentData().toInt(), slot_b_box_->currentData().toInt());
  };
  connect(slot_a_box_, &QComboBox::currentIndexChanged, this, pair);
  connect(slot_b_box_, &QComboBox::currentIndexChanged, this, pair);
  reset_compare();
}

// Every sheet starts on all four, with no image carried over from the previous one.
void BestOfFourWidget::reset_compare() {
  loaded_slots_ = 0;
  reason_chosen_ = false;
  armed_digit_ = -1;
  compare_->clear();
  view_box_->setCurrentIndex(0);
  slot_a_box_->setEnabled(false);
  slot_b_box_->setEnabled(false);
  slot_a_box_->setCurrentIndex(0);
  slot_b_box_->setCurrentIndex(1);
  compare_->set_pair(1, 2);
}

bool BestOfFourWidget::comparing() const { return stack_->currentIndex() == 1; }

void BestOfFourWidget::press_digit(int digit) {
  const QWidget* focused = QApplication::focusWidget();
  if (qobject_cast<const QLineEdit*>(focused) || qobject_cast<const QAbstractSpinBox*>(focused)) return;
  if (!can_pick(digit)) return;
  if (armed_digit_ != digit) {
    armed_digit_ = digit;
    status_label_->setText(digit > 0
        ? QString("Candidate %1 selected. Press %1 again to log it.").arg(digit)
        : QString("Reject all selected. Press 0 again to log it."));
    return;
  }
  submit_pick(digit);
}

void BestOfFourWidget::show_reason_chips(const std::string& sheet_id, const std::string& reviewer, int slot,
                                         const std::vector<std::string>& reasons) {
  hide_reason_chips();
  if (reasons.empty()) return;
  reasons_sheet_ = sheet_id;
  reasons_reviewer_ = reviewer;
  for (const auto& reason : reasons) {
    auto* chip = new QPushButton(QString::fromStdString(reason), reasons_box_);
    chip->setCheckable(true);
    chip->setProperty("reason", QString::fromStdString(reason));
    connect(chip, &QPushButton::toggled, this, [this] { update_save_reasons(); });
    chips_row_->addWidget(chip);
    chips_.push_back(chip);
  }
  reasons_box_->setTitle(QString("Why candidate %1 on the last sheet? Optional.").arg(slot));
  update_save_reasons();
  reasons_box_->show();
}

void BestOfFourWidget::hide_reason_chips() {
  reasons_box_->hide();
  reasons_box_->setEnabled(true);
  for (auto* chip : chips_) {
    chips_row_->removeWidget(chip);
    chip->deleteLater();
  }
  chips_.clear();
  reasons_note_->clear();
  reasons_sheet_.clear();
  reasons_reviewer_.clear();
  update_save_reasons();
}

void BestOfFourWidget::update_save_reasons() {
  bool any = !reasons_note_->text().trimmed().isEmpty();
  for (const auto* chip : chips_) any = any || chip->isChecked();
  reasons_save_->setEnabled(any && !reasons_sheet_.empty());
}

void BestOfFourWidget::save_reasons() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || reasons_sheet_.empty()) return;
  std::vector<std::string> chosen;
  for (const auto* chip : chips_) {
    if (chip->isChecked()) chosen.push_back(chip->property("reason").toString().toStdString());
  }
  const auto payload = build_four_reasons_payload(reasons_sheet_, reasons_reviewer_, chosen,
                                                  reasons_note_->text().trimmed().toStdString());
  const auto object = QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  reasons_box_->setEnabled(false);
  const std::string sheet = reasons_sheet_;
  api_->post_json("/blind4/reasons", object, [this, sheet](const ApiResponse& response) {
    if (sheet != reasons_sheet_) return;  // another pick has replaced or closed these chips
    const auto reply = response.json.object();
    if (!response.ok || !reply.value("logged").toBool() ||
        reply.value("sheet_id").toString().toStdString() != sheet) {
      reasons_box_->setEnabled(true);
      set_error(response.ok ? QString("Could not confirm the saved reasons.")
                            : "Reasons were not saved: " + response.error);
      return;
    }
    hide_reason_chips();
    set_error("Reasons saved.");
  });
#endif
}

void BestOfFourWidget::set_api(ApiClient* api) {
  api_ = api;
  if (api_ && !active_) fetch_next(QString());
}

void BestOfFourWidget::trigger_create() { create_sheet(); }

void BestOfFourWidget::trigger_next() { fetch_next(QString()); }

void BestOfFourWidget::trigger_queue() { build_queue(); }

QString BestOfFourWidget::progress_text() const { return progress_label_->text(); }

bool BestOfFourWidget::manual_form_hidden() const { return setup_box_->isHidden(); }

void BestOfFourWidget::set_next(const FourNext& next, const QString& note) {
  progress_label_->setText(QString::fromStdString(format_four_progress(next.progress)));
  if (!next.has_sheet) {
    active_ = false;
    sheet_ = FourSheet{};
    reset_button_->hide();
    for (int index = 0; index < 4; ++index) {
      image_labels_[index]->clear();
      image_labels_[index]->setText("No sheet loaded");
      pick_buttons_[index]->setEnabled(false);
    }
    reject_button_->setEnabled(false);
    reset_compare();
    setup_box_->setVisible(manual_button_->isChecked());
    const QString state = next.progress.total == 0
        ? QString("The queue is empty. T1-check images in Research > Runs, then add sheets.")
        : QString("All %1 sheets are picked.").arg(next.progress.total);
    status_label_->setText(note.isEmpty() ? state : note + " " + state);
    return;
  }
  if (active_ && sheet_.sheet_id == next.sheet.sheet_id) {
    if (!note.isEmpty()) status_label_->setText(note);
    return;
  }
  set_sheet(next.sheet);
  if (!note.isEmpty()) status_label_->setText(note + " " + status_label_->text());
}

void BestOfFourWidget::fetch_next(const QString& note) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    set_error("Control server is offline.");
    return;
  }
  next_button_->setEnabled(false);
  api_->get_json("/blind4/next", [this, note](const ApiResponse& response) {
    next_button_->setEnabled(true);
    if (!response.ok) {
      set_error("Could not load the next sheet: " + response.error);
      return;
    }
    json_lite::Value root;
    FourNext parsed;
    if (!json_lite::parse(response.json.toJson(QJsonDocument::Compact).toStdString(), root) ||
        !parse_four_next(root, parsed)) {
      set_error("Could not read the next sheet.");
      return;
    }
    set_next(parsed, note);
  });
#else
  Q_UNUSED(note)
#endif
}

void BestOfFourWidget::build_queue() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    set_error("Control server is offline.");
    return;
  }
  queue_button_->setEnabled(false);
  set_error("Adding sheets from T1-checked runs…");
  api_->post_json("/blind4/queue", QJsonObject{{"limit", 200}}, [this](const ApiResponse& response) {
    queue_button_->setEnabled(true);
    if (!response.ok) {
      set_error("Could not add sheets: " + response.error);
      return;
    }
    json_lite::Value root;
    std::string summary;
    if (!json_lite::parse(response.json.toJson(QJsonDocument::Compact).toStdString(), root) ||
        !format_four_queue_result(root, summary)) {
      set_error("Could not read the queue result.");
      return;
    }
    fetch_next(QString::fromStdString(summary));
  });
#endif
}

void BestOfFourWidget::trigger_pick(int selected_slot) { submit_pick(selected_slot); }

QString BestOfFourWidget::sheet_id() const {
  return active_ ? QString::fromStdString(sheet_.sheet_id) : QString();
}

QString BestOfFourWidget::status_text() const { return status_label_->text(); }

int BestOfFourWidget::displayed_candidate_count() const { return active_ ? 4 : 0; }

void BestOfFourWidget::set_error(const QString& text) { status_label_->setText(text); }

void BestOfFourWidget::set_sheet(const FourSheet& sheet) {
  sheet_ = sheet;
  active_ = true;
  last_selected_slot_ = -1;
  setup_box_->hide();
  reset_button_->show();
  reset_compare();
  reject_reason_box_->clear();
  for (const auto& reason : sheet.reject_reasons) {
    const QString value = QString::fromStdString(reason);
    QString label = value;
    label.replace('_', ' ');
    reject_reason_box_->addItem(label, value);
  }
  reject_reason_box_->setCurrentIndex(-1);
  for (int index = 0; index < 4; ++index) {
    image_labels_[index]->setText(QString("Candidate %1\nLoading image…").arg(index + 1));
    pick_buttons_[index]->setEnabled(true);
  }
  reject_button_->setEnabled(reject_reason_box_->count() > 0);
  status_label_->setText("Pick one candidate, or reject all with a reason.");
  load_images();
}

void BestOfFourWidget::set_slot_image(int slot, const QPixmap& image) {
  if (slot < 1 || slot > 4 || image.isNull()) return;
  image_labels_[slot - 1]->setPixmap(image.scaled(520, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  compare_->set_image(slot, image.toImage());
  loaded_slots_ |= 1u << (slot - 1);
}

void BestOfFourWidget::create_sheet() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    set_error("Control server is offline.");
    return;
  }
  std::array<FourCandidate, 4> candidates;
  for (size_t index = 0; index < 4; ++index) {
    const auto& editor = editors_[index];
    candidates[index] = FourCandidate{
        editor.run->text().trimmed().toStdString(),
        editor.file->text().trimmed().toStdString(),
        editor.recipe->text().trimmed().toStdString(),
        editor.seed->text().toLongLong(),
        editor.score->value(),
    };
  }
  const auto payload = build_four_sheet_payload(set_id_edit_->text().trimmed().toStdString(), candidates);
  const auto object = QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  set_error("Creating blind sheet…");
  api_->post_json("/blind4/sheet", object, [this](const ApiResponse& response) {
    if (!response.ok) {
      set_error("Could not create sheet: " + response.error);
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(response.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      set_error("Could not read the new sheet.");
      return;
    }
    FourSheet parsed;
    if (parse_four_sheet(root, parsed)) set_sheet(parsed);
  });
#endif
}

void BestOfFourWidget::load_images() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || !active_) return;
  const QString sheet = QString::fromStdString(sheet_.sheet_id);
  for (int slot = 1; slot <= 4; ++slot) {
    api_->get_bytes(QString("/blind4/image?sheet=%1&slot=%2").arg(sheet, QString::number(slot)),
                    [this, sheet, slot](const ApiResponse& response) {
                      if (!active_ || sheet_id() != sheet) return;
                      if (!response.ok) {
                        image_labels_[slot - 1]->setText("Image failed: " + response.error);
                        return;
                      }
                      QImage image = QImage::fromData(response.raw_body);
                      if (image.isNull()) {
                        image_labels_[slot - 1]->setText("Invalid PNG response");
                        return;
                      }
                      set_slot_image(slot, QPixmap::fromImage(image));
                    });
  }
#endif
}

bool BestOfFourWidget::can_pick(int selected_slot) {
  if (!active_ || selected_slot < 0 || selected_slot > 4) return false;
  if (!reasons_sheet_.empty() && !reasons_box_->isEnabled()) {
    set_error("Waiting for the previous sheet's reasons to save.");
    return false;
  }
  if (!(selected_slot > 0 ? pick_buttons_[selected_slot - 1] : reject_button_)->isEnabled()) return false;
  if (loaded_slots_ != 0xFu) {
    set_error("Wait for all four images before choosing.");
    return false;
  }
  if (selected_slot == 0 && (!reason_chosen_ || reject_reason_box_->currentIndex() < 0)) {
    armed_digit_ = -1;
    set_error("Choose a reject-all reason from the list first.");
    reject_reason_box_->setFocus(Qt::ShortcutFocusReason);
    return false;
  }
  return true;
}

void BestOfFourWidget::submit_pick(int selected_slot) {
  if (!can_pick(selected_slot)) return;
  armed_digit_ = -1;
  last_selected_slot_ = selected_slot;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    set_error("Control server is offline.");
    return;
  }
  const std::string reason = selected_slot == 0
      ? reject_reason_box_->currentData().toString().toStdString()
      : std::string();
  const std::string picked_sheet = sheet_.sheet_id;
  const std::string reviewer = reviewer_edit_->text().trimmed().toStdString();
  const auto payload = build_four_pick_payload(picked_sheet, reviewer, selected_slot, reason);
  const auto object = QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  for (auto* button : pick_buttons_) button->setEnabled(false);
  reject_button_->setEnabled(false);
  set_error("Appending pick…");
  api_->post_json("/blind4/pick", object,
                  [this, selected_slot, picked_sheet, reviewer](const ApiResponse& response) {
    if (!active_ || sheet_.sheet_id != picked_sheet) return;
    const auto reply = response.json.object();
    if (!response.ok || !reply.value("logged").toBool() ||
        reply.value("sheet_id").toString().toStdString() != picked_sheet ||
        reply.value("selected_slot").toInt(-1) != selected_slot) {
      for (auto* button : pick_buttons_) button->setEnabled(true);
      reject_button_->setEnabled(reject_reason_box_->count() > 0);
      set_error(response.ok ? QString("Could not confirm this pick.") : "Pick was not logged: " + response.error);
      return;
    }
    const int count = reply.value("pick_count").toInt();
    const QString logged = selected_slot == 0
        ? QString("Reject-all logged. Total picks: %1.").arg(count)
        : QString("Candidate %1 logged. Total picks: %2.").arg(selected_slot).arg(count);
    status_label_->setText(logged);
    json_lite::Value root;
    if (selected_slot != 0 &&
        json_lite::parse(response.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      show_reason_chips(picked_sheet, reviewer, selected_slot, parse_four_win_reasons(root));
    } else {
      hide_reason_chips();
    }
    fetch_next(logged);
  });
#endif
}

}  // namespace rp::dashboard::blind
