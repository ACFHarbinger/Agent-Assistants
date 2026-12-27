#include "private_catalog_discovery.hpp"

#include <QCheckBox>
#include <QGridLayout>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include <utility>

#include "private_catalog_controls.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::private_catalog {

namespace {
QLabel* preview_box(QWidget* parent, const char* name, const QString& caption) {
  auto* box = plain_label(parent);
  box->setObjectName(name);
  box->setAccessibleName(caption);
  box->setAlignment(Qt::AlignCenter);
  box->setMinimumSize(100, 84);
  box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  return box;
}

void filter_choices(QComboBox* box, const QString& prompt, const QJsonArray& rows,
                    const QString& id) {
  const QSignalBlocker block(box);
  const auto held = box->currentData();
  choices(box, rows, id);
  box->insertItem(0, prompt, QString{});
  box->setCurrentIndex(qMax(0, box->findData(held)));
}
}  // namespace

DiscoveryPage::DiscoveryPage(CatalogWorkspace::Fetch fetch, Navigate navigate, QWidget* parent)
    : QWidget(parent), fetch_(std::move(fetch)) {
  auto* layout = new QVBoxLayout(this);
  auto* form = new QGridLayout;
  auto field = [this, form](int row, int col, const QString& text, QWidget* input) {
    auto* label = new QLabel(text, this);
    label->setBuddy(input);
    form->addWidget(label, row, col);
    form->addWidget(input, row, col + 1);
    form->setColumnStretch(col + 1, 1);
  };
  auto filter = [this](const char* name) {
    auto* combo = new QComboBox(this);
    combo->setObjectName(name);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(10);
    connect(combo, &QComboBox::currentIndexChanged, this, &DiscoveryPage::schedule);
    return combo;
  };

  debounce_ = new QTimer(this);
  debounce_->setSingleShot(true);
  debounce_->setInterval(220);
  connect(debounce_, &QTimer::timeout, this, &DiscoveryPage::search);
  include_ = edit("catalogSearchTags", this);
  exclude_ = edit("catalogExcludeTags", this);
  include_->setPlaceholderText(tr("e.g. warm, brass"));
  exclude_->setPlaceholderText(tr("Comma-separated tags"));
  for (auto* input : {include_, exclude_}) {
    connect(input, &QLineEdit::textChanged, this, &DiscoveryPage::schedule);
    connect(input, &QLineEdit::returnPressed, this, &DiscoveryPage::search);
  }
  seed_ = filter("catalogSearchSeed");
  family_ = filter("catalogExcludeFamily");
  card_ = filter("catalogSearchCard");
  field(0, 0, tr("Query tags"), include_);
  field(0, 2, tr("Exclude tags"), exclude_);
  field(1, 0, tr("Similar to"), seed_);
  field(1, 2, tr("Exclude family"), family_);
  field(2, 0, tr("Hide passes for"), card_);
  auto* actions = new QHBoxLayout;
  vocabulary_ = new QComboBox(this);
  vocabulary_->setObjectName("catalogTagPicker");
  vocabulary_->setAccessibleName(tr("Add a reviewed tag to the search"));
  vocabulary_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  vocabulary_->setMinimumContentsLength(12);
  connect(vocabulary_, &QComboBox::activated, this, [this](int index) {
    if (index <= 0) return;
    const auto tag = vocabulary_->itemText(index);
    auto active = tag_names(tag_list(include_));
    if (!active.contains(tag, Qt::CaseInsensitive)) active.append(tag);
    vocabulary_->setCurrentIndex(0);
    include_->setText(active.join(", "));
    include_->setFocus();
  });
  auto* clear = button(tr("Reset"), "catalogResetSearch", this);
  auto* run = button(tr("Search"), "catalogSearch", this);
  actions->addWidget(vocabulary_, 1);
  actions->addWidget(clear);
  actions->addWidget(run);
  form->addLayout(actions, 2, 2, 1, 2);
  layout->addLayout(form);

  blend_ = new QWidget(this);
  blend_->hide();
  auto* mix = new QHBoxLayout(blend_);
  mix->setContentsMargins(0, 0, 0, 0);
  hybrid_ = new QCheckBox(blend_);
  hybrid_->setObjectName("catalogHybrid");
  mix->addWidget(hybrid_);
  mix->addStretch();
  auto weight = [this, mix](const char* name, const QString& text, int initial) {
    auto* box = new QSpinBox(blend_);
    box->setObjectName(name);
    box->setRange(0, 100);
    box->setValue(initial);
    box->setAccessibleName(tr("%1 weight").arg(text));
    auto* label = new QLabel(text, blend_);
    label->setBuddy(box);
    mix->addWidget(label);
    mix->addWidget(box);
    connect(box, &QSpinBox::valueChanged, this, &DiscoveryPage::schedule);
    return box;
  };
  tags_ = weight("catalogTagsWeight", tr("Tags"), 50);
  dino_ = weight("catalogDinoWeight", tr("DINOv2"), 25);
  siglip_ = weight("catalogSiglipWeight", tr("SigLIP"), 25);
  layout->addWidget(blend_);
  connect(hybrid_, &QCheckBox::toggled, this, &DiscoveryPage::schedule);
  connect(run, &QPushButton::clicked, this, &DiscoveryPage::search);
  connect(clear, &QPushButton::clicked, this, [this] {
    use_seed({});
    tags_->setValue(50);
    dino_->setValue(25);
    siglip_->setValue(25);
    search();
    include_->setFocus();
  });

  status_ = plain_label(this);
  status_->setObjectName("catalogSearchStatus");
  layout->addWidget(status_);
  auto* split = new QSplitter(Qt::Horizontal, this);
  split->setChildrenCollapsible(false);
  results_ = table({tr("Reference"), tr("Score"), tr("Matched tags")}, "catalogSearchResults", split);
  results_->setAccessibleName(tr("Ranked references"));
  results_->setSelectionMode(QAbstractItemView::SingleSelection);
  results_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
  results_->setColumnWidth(0, 165);
  auto* comparison = new QWidget(split);
  auto* detail = new QVBoxLayout(comparison);
  ui::theme_gaps(comparison, detail, nullptr, {"space_lg", "0", "0", "0"});
  heading_ = plain_label(comparison);
  auto heading_font = heading_->font();
  heading_font.setBold(true);
  heading_->setFont(heading_font);
  heading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  detail->addWidget(heading_);
  auto* images = new QHBoxLayout;
  seed_image_ = preview_box(comparison, "catalogSeedPreview", tr("Starting reference"));
  result_image_ = preview_box(comparison, "catalogResultPreview", tr("Selected match"));
  images->addWidget(seed_image_, 1);
  images->addWidget(result_image_, 1);
  detail->addLayout(images, 1);
  auto* scroll = new QScrollArea(comparison);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  scroll->setMinimumHeight(72);
  details_ = plain_label(scroll);
  details_->setObjectName("catalogMatchDetails");
  ui::theme_label_margin(details_, "space_md");
  details_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  scroll->setWidget(details_);
  detail->addWidget(scroll, 1);
  auto* links = new QHBoxLayout;
  open_ = button(tr("Open reference"), "catalogOpenResult", comparison);
  trace_ = button(tr("Trace uses"), "catalogTraceResult", comparison);
  review_ = button(tr("Review on card"), "catalogReviewResult", comparison);
  links->addWidget(open_);
  links->addWidget(trace_);
  links->addWidget(review_);
  detail->addLayout(links);
  split->setSizes({480, 400});
  layout->addWidget(split, 1);
  connect(results_, &QTableWidget::currentCellChanged, this, [this](int row) { compare(row); });
  connect(results_, &QTableWidget::cellDoubleClicked, open_, &QPushButton::click);
  connect(open_, &QPushButton::clicked, this, [this, navigate] {
    if (!selection_.isEmpty()) navigate(selection_, Destination::Reference);
  });
  connect(trace_, &QPushButton::clicked, this, [this, navigate] {
    if (!selection_.isEmpty()) navigate(selection_, Destination::Trace);
  });
  connect(review_, &QPushButton::clicked, this, [this, navigate] {
    if (!selection_.isEmpty() && !selected_card().isEmpty()) navigate(selection_, Destination::Review);
  });
  invalidate();
}

void DiscoveryPage::set_choices(const QJsonArray& refs, const QJsonArray& cards, bool hybrid_available) {
  invalidate();
  QSet<QString> seen;
  QSet<QString> vocabulary;
  QJsonArray families;
  for (const auto& ref : refs) {
    for (const auto& tag : ref.toObject().value("tags").toArray()) vocabulary.insert(tag.toString());
    for (const auto& family : ref.toObject().value("families").toArray()) {
      const auto id = family.toObject().value("family_id").toString();
      if (!seen.contains(id)) families.append(family);
      seen.insert(id);
    }
  }
  auto sorted = vocabulary.values();
  sorted.sort();
  vocabulary_->clear();
  vocabulary_->addItem(tr("Add reviewed tag…"));
  vocabulary_->addItems(sorted);
  filter_choices(seed_, tr("No starting reference"), refs, "ref_id");
  filter_choices(family_, tr("Keep all families"), families, "family_id");
  filter_choices(card_, tr("Show all decisions"), cards, "asset_id");
  blend_->setVisible(hybrid_available);
  update_blend();
}

void DiscoveryPage::update_blend() {
  const bool ready = !blend_->isHidden() && seed_->currentIndex() > 0;
  hybrid_->setText(ready ? tr("Hybrid ranking") : tr("Choose a reference for hybrid ranking"));
  hybrid_->setEnabled(ready);
  if (!ready) {
    const QSignalBlocker block(hybrid_);
    hybrid_->setChecked(false);
  }
  for (auto* weight : {tags_, dino_, siglip_}) weight->setEnabled(hybrid_->isChecked());
}

QString DiscoveryPage::selected_card() const {
  return card_->currentData().toString();
}

void DiscoveryPage::use_seed(const QString& ref) {
  include_->clear();
  exclude_->clear();
  seed_->setCurrentIndex(qMax(0, seed_->findData(ref)));
  family_->setCurrentIndex(0);
  card_->setCurrentIndex(0);
  invalidate();
}

void DiscoveryPage::invalidate() {
  debounce_->stop();
  ++search_serial_;
  query_tags_.clear();
  weights_ = {};
  status_->clear();
  seed_image_->clear();
  seed_image_->hide();
  const QSignalBlocker block(results_);
  results_->setRowCount(0);
  compare(-1);
}

void DiscoveryPage::schedule() {
  // Retire old matches immediately, even during the typing delay.
  update_blend();
  invalidate();
  status_->setText(tr("Searching…"));
  debounce_->start();
}

void DiscoveryPage::search() {
  invalidate();
  const auto serial = search_serial_;
  QJsonObject request{{"op", "discover"}, {"tags", tag_list(include_)},
                      {"exclude_tags", tag_list(exclude_)}};
  if (seed_->currentIndex() > 0) request.insert("seed_ref_id", seed_->currentData().toString());
  if (hybrid_->isChecked()) {
    if (!dino_->value() && !siglip_->value()) {
      status_->setText(tr("Give DINOv2 or SigLIP a positive weight, or turn off hybrid ranking."));
      return;
    }
    request.insert("weights", QJsonObject{{"tags", tags_->value()}, {"dinov2", dino_->value()},
                                          {"siglip", siglip_->value()}});
  }
  if (!selected_card().isEmpty()) request.insert("asset_id", selected_card());
  if (family_->currentIndex() > 0)
    request.insert("exclude_family_ids", QJsonArray{family_->currentData().toString()});
  status_->setText(tr("Searching…"));
  fetch_("query", request, [this, serial](const ApiResponse& r) {
    if (serial != search_serial_) return;
    if (!r.ok || !r.json.object().value("rows").isArray()) {
      status_->setText(tr("Search unavailable. Check the filters and use up to 32 tags per field."));
      return;
    }
    if (hybrid_->isChecked() != r.json.object().value("weights").isObject()) {
      status_->setText(tr("The requested ranking is unavailable."));
      return;
    }
    populate(r.json.object());
  });
}

void DiscoveryPage::populate(const QJsonObject& response) {
  const auto rows = response.value("rows").toArray();
  query_tags_ = tag_names(response.value("query_tags").toArray());
  weights_ = response.value("weights").toObject();
  const bool browse = query_tags_.isEmpty() && weights_.isEmpty();
  results_->horizontalHeaderItem(2)->setText(browse ? tr("Reviewed tags") : tr("Matched tags"));
  results_->setColumnHidden(1, browse);
  if (rows.isEmpty()) {
    status_->setText(browse && seed_->currentIndex() > 0
        ? tr("No matches. The starting reference has no reviewed tags.")
        : tr("No matches. Try fewer exclusions or choose a reviewed tag."));
    return;
  }
  const auto total = response.value("total").toInt();
  const auto count = rows.size() == total ? QString::number(total) : tr("%1 of %2").arg(rows.size()).arg(total);
  if (!weights_.isEmpty()) {
    status_->setText(tr("%1 found · Relative weights let images match even without shared tags.").arg(count));
  } else {
    status_->setText(browse
        ? tr("%1 found · Browse all eligible references or enter a tag to rank them.").arg(count)
        : tr("%1 found · Score is the share of unique tags in common.").arg(count));
  }
  for (const auto& entry : rows) {
    const auto row = entry.toObject();
    const auto percent = row.value("score").toDouble() * 100;
    const auto score = browse ? QStringLiteral("—")
        : tr("%1%").arg(percent, 0, 'f', weights_.isEmpty() ? 0 : 2);
    add_row(results_, {row.value("label").toString(), score,
                       tag_names(row.value(browse ? "tags" : "matched_tags").toArray()).join(", ")});
    auto* item = results_->item(results_->rowCount() - 1, 0);
    item->setData(Qt::UserRole, row.value("ref_id").toString());
    item->setData(Qt::UserRole + 1, row);
  }
  if (seed_->currentIndex() > 0) {
    seed_image_->show();
    preview(seed_image_, seed_->currentData().toString());
  }
  results_->setCurrentCell(0, 0);
}

void DiscoveryPage::compare(int row) {
  ++selection_serial_;
  result_image_->clear();
  heading_->clear();
  details_->clear();
  auto* item = results_->item(row, 0);
  open_->setEnabled(item != nullptr);
  trace_->setEnabled(item != nullptr);
  review_->setVisible(!selected_card().isEmpty());
  review_->setEnabled(item != nullptr);
  selection_ = item ? item->data(Qt::UserRole).toString() : QString{};
  if (!item) return;
  const auto match = item->data(Qt::UserRole + 1).toJsonObject();
  QStringList families;
  for (const auto& family : match.value("families").toArray())
    families.append(family.toObject().value("label").toString());
  const auto tags = tag_names(match.value("tags").toArray());
  QStringList missing;
  for (const auto& tag : query_tags_)
    if (!tags.contains(tag)) missing.append(tag);
  heading_->setText(seed_->currentIndex() > 0
      ? tr("%1  →  %2").arg(seed_->currentText(), item->text()) : item->text());
  QStringList lines;
  if (!weights_.isEmpty()) {
    const auto parts = match.value("components").toObject();
    auto part = [&](const QString& name, const QString& key) {
      return tr("%1 %2 (%3%)").arg(name).arg(parts.value(key).toDouble(), 0, 'f', 3)
          .arg(weights_.value(key).toDouble() * 100, 0, 'f', 1);
    };
    lines.append(part(tr("Tag overlap"), "tags"));
    lines.append(part(tr("DINOv2 cosine"), "dinov2"));
    lines.append(part(tr("SigLIP cosine"), "siglip"));
    lines.append(tr("Weights in parentheses. Cosines scale from −1…1 to 0…1 before blending."));
  }
  if (!families.isEmpty()) lines.append(tr("Source · %1").arg(families.join(", ")));
  if (!query_tags_.isEmpty()) {
    const auto common = match.value("matched_tags").toArray().size();
    lines.append(tr("%1 of %2 distinct tags in common").arg(common).arg(tags.size() + missing.size()));
  }
  lines.append(tags.isEmpty() ? tr("No reviewed tags") : tr("Tags · %1").arg(tags.join(", ")));
  if (!missing.isEmpty()) lines.append(tr("Missing · %1").arg(missing.join(", ")));
  details_->setText(lines.join('\n'));
  preview(result_image_, selection_);
}

void DiscoveryPage::preview(QLabel* target, const QString& id) {
  const auto query = search_serial_;
  const auto selection = selection_serial_;
  fetch_("preview", {{"ref_id", id}}, [this, target, query, selection](const ApiResponse& r) {
    if (query != search_serial_ || (target == result_image_ && selection != selection_serial_)) return;
    show_preview(target, r, {seed_->currentIndex() > 0 ? 168 : 240, 150});
  });
}

}  // namespace rp::dashboard::private_catalog
