#include "private_catalog_workspace.hpp"

#include "private_catalog_controls.hpp"
#include "private_catalog_discovery.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <utility>

namespace rp::dashboard::private_catalog {

namespace {
QString display_name(const QJsonArray& rows, const QString& id, const QString& key) {
  for (const auto& entry : rows) {
    if (entry.toObject().value(id).toString() == key)
      return entry.toObject().value("label").toString(key);
  }
  return key;
}

void mark_draft(QListWidgetItem* item, bool dirty) {
  auto font = item->font();
  font.setItalic(dirty);
  item->setFont(font);
}
}  // namespace

CatalogWorkspace::CatalogWorkspace(Fetch fetch, QWidget* parent)
    : QWidget(parent), fetch_(std::move(fetch)) {
  setObjectName("catalogSession");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  pages_ = new QTabWidget(this);
  pages_->setObjectName("catalogPages");
  pages_->addTab(make_references(), tr("References"));
  pages_->addTab(make_cards(), tr("Curator cards"));
  pages_->addTab(make_trace(), tr("Asset trace"));
  pages_->addTab(make_seed(), tr("Seed reconciliation"));
  discovery_ = new DiscoveryPage(fetch_, [this](const QString& id, DiscoveryPage::Destination dest) {
    if (dest == DiscoveryPage::Destination::Review) {
      const auto index = card_choice_->findData(discovery_->selected_card());
      if (index < 0) return;
      const QSignalBlocker block(card_choice_);
      card_choice_->setCurrentIndex(index);
      card_tabs_->setCurrentIndex(0);
      pages_->setCurrentIndex(1);
      load_card(id);
      return;
    }
    if (dest == DiscoveryPage::Destination::Trace) {
      const QSignalBlocker direction(trace_direction_), start(trace_start_);
      trace_direction_->setCurrentIndex(1);
      choices(trace_start_, refs_, "ref_id");
      trace_start_->setCurrentIndex(trace_start_->findData(id));
      pages_->setCurrentIndex(2);
      return;
    }
    for (int i = 0; i < references_->count(); ++i) {
      if (references_->item(i)->data(Qt::UserRole).toString() == id) {
        references_->setCurrentRow(i);
        pages_->setCurrentIndex(0);
        break;
      }
    }
  }, pages_);
  pages_->addTab(discovery_, tr("Discovery"));
  root->addWidget(pages_, 1);
  message_ = plain_label(this);
  message_->setObjectName("catalogNotice");
  root->addWidget(message_);
  connect(pages_, &QTabWidget::currentChanged, this, [this] { refresh_visible_report(); });
}

void CatalogWorkspace::open() { load_overview(); }

void CatalogWorkspace::query(const QJsonObject& request, JsonDone done) {
  fetch_("query", request, [this, done = std::move(done)](const ApiResponse& r) {
    if (r.ok && r.json.isObject()) {
      done(r.json.object());
    } else {
      message_->setText(tr("The catalog could not read this selection."));
    }
  });
}

void CatalogWorkspace::mutate(const QJsonObject& request, std::function<void()> refresh) {
  if (writing_) return;
  writing_ = true;
  setEnabled(false);
  message_->setText(tr("Saving…"));
  fetch_("query", request, [this, refresh = std::move(refresh)](const ApiResponse& r) {
    writing_ = false;
    setEnabled(true);
    if (!r.ok || !r.json.object().value("ok").toBool()) {
      message_->setText(tr("Changes could not be saved. Check the selection and required fields."));
      return;
    }
    ++overview_request_;
    clear_reports();
    message_->setText(tr("Changes saved."));
    refresh();
  });
}

void CatalogWorkspace::load_overview(const QString& selected_ref) {
  const auto serial = ++overview_request_;
  query({{"op", "overview"}}, [this, serial, selected_ref](const QJsonObject& overview) {
    if (serial != overview_request_) return;
    loading_choices_ = true;
    refs_ = overview.value("refs").toArray();
    cards_ = overview.value("cards").toArray();
    discovery_->set_choices(refs_, cards_);
    references_->clear();
    int row = 0;
    for (const auto& value : refs_) {
      const auto ref = value.toObject();
      auto* item = new QListWidgetItem(ref.value("label").toString(), references_);
      item->setData(Qt::UserRole, ref.value("ref_id").toString());
      mark_draft(item, drafts_.contains(ref.value("ref_id").toString()));
      if (!selected_ref.isEmpty() && item->data(Qt::UserRole).toString() == selected_ref)
        row = references_->count() - 1;
    }
    if (references_->count()) references_->setCurrentRow(row);
    choices(card_choice_, cards_, "asset_id");
    const bool assets = trace_direction_->currentIndex() == 0;
    choices(trace_start_, assets ? cards_ : refs_, assets ? "asset_id" : "ref_id");
    loading_choices_ = false;
    select_ref();
    load_card();
    refresh_visible_report();
    const auto counts = overview.value("counts").toObject();
    message_->setText(tr("%1 cards · %2 decisions · %3 distinctions")
                          .arg(counts.value("cards").toInt())
                          .arg(counts.value("decisions").toInt())
                          .arg(counts.value("distinctions").toInt()));
  });
}

QWidget* CatalogWorkspace::make_references() {
  auto* page = new QWidget;
  auto* layout = new QHBoxLayout(page);
  auto* split = new QSplitter(Qt::Horizontal, page);
  layout->addWidget(split);
  references_ = new QListWidget(split);
  references_->setObjectName("catalogReferences");
  references_->setAccessibleName(tr("References"));
  ref_fields_ = new QWidget(split);
  ref_fields_->setEnabled(false);
  auto* detail = new QVBoxLayout(ref_fields_);
  preview_ = plain_label(ref_fields_);
  preview_->setObjectName("catalogPreview");
  preview_->setAlignment(Qt::AlignCenter);
  preview_->setAccessibleName(tr("Synthetic reference preview"));
  detail->addWidget(preview_, 1);
  auto* form = new QFormLayout;
  label_ = edit("catalogLabel", ref_fields_);
  note_ = edit("catalogNote", ref_fields_);
  reviewed_tags_ = edit("catalogReviewedTags", ref_fields_);
  reviewed_tags_->setPlaceholderText(tr("Separate tags with commas"));
  form->addRow(tr("Label"), label_);
  form->addRow(tr("Curator note"), note_);
  form->addRow(tr("Reviewed tags"), reviewed_tags_);
  detail->addLayout(form);

  auto* actions = new QHBoxLayout;
  auto* save = button(tr("Save reference"), "catalogSaveReference", ref_fields_);
  discard_ = button(tr("Discard draft"), "catalogDiscardDraft", ref_fields_);
  discard_->setEnabled(false);
  auto* similar = button(tr("Find similar"), "catalogFindSimilar", ref_fields_);
  auto* remove = button(tr("Delete reference…"), "catalogDeleteReference", ref_fields_);
  actions->addWidget(save);
  actions->addWidget(discard_);
  actions->addWidget(similar);
  actions->addStretch();
  actions->addWidget(remove);
  detail->addLayout(actions);
  split->setStretchFactor(1, 2);
  connect(references_, &QListWidget::currentRowChanged, this, [this] {
    if (!loading_choices_) select_ref();
  });
  for (auto* field : {label_, note_, reviewed_tags_})
    connect(field, &QLineEdit::textChanged, this, &CatalogWorkspace::update_draft);
  connect(discard_, &QPushButton::clicked, this, [this] {
    label_->setText(saved_.label);
    note_->setText(saved_.note);
    reviewed_tags_->setText(saved_.tags);
    message_->setText(tr("Draft discarded."));
  });
  connect(similar, &QPushButton::clicked, this, [this] {
    if (reviewed_tags_->text() != saved_.tags) {
      message_->setText(tr("Save the edited tags before looking for similar references."));
      return;
    }
    discovery_->use_seed(ref_id());
    pages_->setCurrentWidget(discovery_);
  });
  connect(save, &QPushButton::clicked, this, [this] {
    const auto id = ref_id();
    if (id.isEmpty() || label_->text().trimmed().isEmpty()) return;
    mutate({{"op", "edit-ref"}, {"ref_id", id}, {"label", label_->text()},
            {"note", note_->text()}, {"tags", tag_list(reviewed_tags_)}},
           [this, id] {
             drafts_.remove(id);
             ref_fields_->setEnabled(false);
             load_overview(id);
           });
  });
  connect(remove, &QPushButton::clicked, this, [this] {
    const auto id = ref_id();
    if (id.isEmpty()) return;
    auto* confirm = new QMessageBox(QMessageBox::Question, tr("Delete reference"),
        tr("Delete this synthetic reference and its associated curator notes?"),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm->setDefaultButton(QMessageBox::Cancel);
    confirm->setAttribute(Qt::WA_DeleteOnClose);
    connect(confirm, &QMessageBox::finished, this, [this, id](int result) {
      if (result == QMessageBox::Yes)
        mutate({{"op", "delete-ref"}, {"ref_id", id}}, [this, id] {
          drafts_.remove(id);
          references_->setCurrentRow(-1);
          load_overview();
        });
    });
    confirm->open();
  });
  return page;
}

QString CatalogWorkspace::ref_id() const {
  const auto* entry = references_->currentItem();
  return entry ? entry->data(Qt::UserRole).toString() : QString{};
}

void CatalogWorkspace::update_draft() {
  if (!ref_fields_->isEnabled() || ref_id().isEmpty()) return;
  const ReferenceDraft draft{label_->text(), note_->text(), reviewed_tags_->text()};
  const bool dirty = draft.label != saved_.label || draft.note != saved_.note || draft.tags != saved_.tags;
  if (dirty) drafts_.insert(ref_id(), draft);
  else drafts_.remove(ref_id());
  discard_->setEnabled(dirty);
  mark_draft(references_->currentItem(), dirty);
}

void CatalogWorkspace::select_ref() {
  const auto id = ref_id();
  const auto serial = ++ref_request_;
  ref_fields_->setEnabled(false);
  saved_ = {};
  label_->setText({});
  note_->setText({});
  reviewed_tags_->setText({});
  preview_->clear();
  if (id.isEmpty()) return;
  const auto tags = refs_.at(references_->currentRow()).toObject().value("tags").toArray();
  query({{"op", "show"}, {"ref_id", id}}, [this, serial, tags, id](const QJsonObject& ref) {
    if (serial != ref_request_) return;
    saved_ = {ref.value("label").toString(), ref.value("note").toString(), tag_names(tags).join(", ")};
    const auto display = drafts_.value(id, saved_);
    label_->setText(display.label);
    note_->setText(display.note);
    reviewed_tags_->setText(display.tags);
    discard_->setEnabled(drafts_.contains(id));
    ref_fields_->setEnabled(true);
  });
  fetch_("preview", {{"ref_id", id}}, [this, serial](const ApiResponse& r) {
    if (serial != ref_request_) return;
    show_preview(preview_, r, {240, 160});
  });
}

QWidget* CatalogWorkspace::make_cards() {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  auto* select = new QFormLayout;
  card_choice_ = new QComboBox(page);
  card_choice_->setObjectName("catalogCards");
  select->addRow(tr("Card and form"), card_choice_);
  layout->addLayout(select);

  card_fields_ = new QWidget(page);
  auto* fields = new QVBoxLayout(card_fields_);
  fields->setContentsMargins(0, 0, 0, 0);
  asset_handle_ = plain_label(card_fields_);
  asset_handle_->setObjectName("catalogAssetHandle");
  fields->addWidget(asset_handle_);
  card_tabs_ = new QTabWidget(card_fields_);
  card_tabs_->setObjectName("catalogCardPages");
  fields->addWidget(card_tabs_, 1);
  layout->addWidget(card_fields_, 1);

  auto* evidence = new QWidget(card_tabs_);
  auto* form = new QFormLayout(evidence);
  donor_ref_ = new QComboBox(evidence);
  donor_ref_->setObjectName("catalogDonorRef");
  form->addRow(tr("Reference"), donor_ref_);
  candidates_only_ = new QCheckBox(tr("Show candidates only"), evidence);
  candidates_only_->setObjectName("catalogCandidatesOnly");
  candidates_only_->setChecked(true);
  form->addRow(QString{}, candidates_only_);
  connect(candidates_only_, &QCheckBox::toggled, this, [this] { update_reference_choices(); });
  slot_ = new QComboBox(evidence);
  slot_->setObjectName("catalogSlot");
  slot_->setEditable(true);
  slot_->setInsertPolicy(QComboBox::NoInsert);
  slot_->lineEdit()->setPlaceholderText(tr("e.g. silhouette"));
  form->addRow(tr("Donor slot"), slot_);
  attribution_ = edit("catalogAttribution", evidence);
  form->addRow(tr("Attribution"), attribution_);
  auto* donor_actions = new QHBoxLayout;
  auto* save_donor = button(tr("Save attribution"), "catalogSaveDonor", evidence);
  auto* clear_donor = button(tr("Clear attribution"), "catalogClearDonor", evidence);
  donor_actions->addWidget(save_donor);
  donor_actions->addWidget(clear_donor);
  donor_actions->addStretch();
  form->addRow(QString{}, donor_actions);
  decision_ = new QComboBox(evidence);
  decision_->setObjectName("catalogDecision");
  decision_->addItem(tr("Choose a decision"), QString{});
  decision_->addItem(tr("Accept"), "accept");
  decision_->addItem(tr("Hold"), "hold");
  decision_->addItem(tr("Pass"), "pass");
  form->addRow(tr("Review decision"), decision_);
  reason_ = edit("catalogReason", evidence);
  form->addRow(tr("Reason"), reason_);
  auto* decision_actions = new QHBoxLayout;
  auto* save_decision = button(tr("Save decision"), "catalogSaveDecision", evidence);
  auto* clear_decision = button(tr("Clear decision"), "catalogClearDecision", evidence);
  decision_actions->addWidget(save_decision);
  decision_actions->addWidget(clear_decision);
  decision_actions->addStretch();
  form->addRow(QString{}, decision_actions);
  card_tabs_->addTab(evidence, tr("Attributions and decisions"));

  auto* compare = new QWidget(card_tabs_);
  auto* pairs = new QFormLayout(compare);
  other_ = new QComboBox(compare);
  other_->setObjectName("catalogCompareCard");
  distinction_ = edit("catalogDistinction", compare);
  pairs->addRow(tr("Compare with"), other_);
  pairs->addRow(tr("Distinguishing detail"), distinction_);
  auto* distinction_actions = new QHBoxLayout;
  auto* save_pair = button(tr("Save distinction"), "catalogSaveDistinction", compare);
  auto* clear_pair = button(tr("Clear distinction"), "catalogClearDistinction", compare);
  distinction_actions->addWidget(save_pair);
  distinction_actions->addWidget(clear_pair);
  distinction_actions->addStretch();
  pairs->addRow(QString{}, distinction_actions);
  card_tabs_->addTab(compare, tr("Pair distinctions"));

  card_fields_->setEnabled(false);
  connect(card_choice_, &QComboBox::currentIndexChanged, this, [this] { if (!loading_choices_) load_card(); });
  connect(donor_ref_, &QComboBox::currentIndexChanged, this, [this] { show_curator_fields(); });
  connect(slot_, &QComboBox::currentTextChanged, this, [this](const QString& slot) {
    attribution_->setText(card_.value("donors").toObject().value(slot).toObject()
                              .value(donor_ref_->currentData().toString()).toString());
  });
  connect(other_, &QComboBox::currentIndexChanged, this, [this] {
    distinction_->setText(card_.value("distinctions").toObject().value(other_->currentData().toString()).toString());
  });

  auto store_donor = [this](bool remove) {
    const auto ref = donor_ref_->currentData().toString();
    const auto slot = slot_->currentText().trimmed();
    if (ref.isEmpty() || slot.isEmpty() || (!remove && attribution_->text().trimmed().isEmpty())) return;
    // The domain replaces one complete slot. Preserve other donors in it.
    auto donors = card_.value("donors").toObject().value(slot).toObject();
    if (remove) donors.remove(ref); else donors.insert(ref, attribution_->text());
    mutate({{"op", "set-donors"}, {"asset_id", card_choice_->currentData().toString()},
            {"slot", slot}, {"attributions", donors}}, [this] { load_card(); });
  };
  connect(save_donor, &QPushButton::clicked, this, [store_donor] { store_donor(false); });
  connect(clear_donor, &QPushButton::clicked, this, [store_donor] { store_donor(true); });
  auto store_review = [this](bool remove) {
    const auto ref = donor_ref_->currentData().toString();
    const auto decision = decision_->currentData().toString();
    if (ref.isEmpty() || (!remove && (decision.isEmpty() || reason_->text().trimmed().isEmpty()))) return;
    mutate({{"op", "review"}, {"asset_id", card_choice_->currentData().toString()}, {"ref_id", ref},
            {"decision", remove ? QJsonValue::Null : QJsonValue(decision)},
            {"reason", reason_->text()}}, [this] { load_card(); });
  };
  connect(save_decision, &QPushButton::clicked, this, [store_review] { store_review(false); });
  connect(clear_decision, &QPushButton::clicked, this, [store_review] { store_review(true); });
  auto store_pair = [this](bool remove) {
    const auto other = other_->currentData().toString();
    if (other.isEmpty() || (!remove && distinction_->text().trimmed().isEmpty())) return;
    mutate({{"op", "distinguish"}, {"asset_id", card_choice_->currentData().toString()},
            {"other_asset_id", other}, {"note", remove ? QJsonValue::Null : QJsonValue(distinction_->text())}},
           [this] { load_card(); });
  };
  connect(save_pair, &QPushButton::clicked, this, [store_pair] { store_pair(false); });
  connect(clear_pair, &QPushButton::clicked, this, [store_pair] { store_pair(true); });
  return page;
}

void CatalogWorkspace::load_card(const QString& selected_ref) {
  const auto serial = ++card_request_;
  const auto asset = card_choice_->currentData().toString();
  card_fields_->setEnabled(false);
  card_ = {};
  show_curator_fields();
  distinction_->clear();
  asset_handle_->clear();
  if (asset.isEmpty()) return;
  query({{"op", "card"}, {"asset_id", asset}}, [this, serial, asset, selected_ref](const QJsonObject& row) {
    if (serial != card_request_) return;
    card_ = row;
    for (const auto& value : cards_) {
      const auto card = value.toObject();
      if (card.value("asset_id").toString() == asset) {
        asset_handle_->setText(tr("Form %1 · Receipt %2")
                            .arg(card.value("form_id").toString(), card.value("asset_handle").toString()));
        break;
      }
    }
    const auto old_slot = slot_->currentText();
    const auto donor_slots = card_.value("donors").toObject().keys();
    {
      const QSignalBlocker block(slot_);
      slot_->clear();
      slot_->addItems(donor_slots);
      if (donor_slots.contains(old_slot)) slot_->setCurrentText(old_slot);
    }
    choices(other_, cards_, "asset_id", asset);
    distinction_->setText(card_.value("distinctions").toObject().value(other_->currentData().toString()).toString());
    update_reference_choices();
    if (!selected_ref.isEmpty()) {
      donor_ref_->setCurrentIndex(donor_ref_->findData(selected_ref));
      if (donor_ref_->currentIndex() < 0)
        message_->setText(tr("The match is no longer a candidate for this card."));
    }
    card_fields_->setEnabled(true);
  });
}

void CatalogWorkspace::update_reference_choices() {
  if (candidates_only_->isChecked()) {
    // Preserve the backend's suggestion order and its suppression of passed references.
    QJsonArray rows;
    for (const auto& value : card_.value("candidates").toArray()) {
      const auto id = value.toString();
      rows.append(QJsonObject{{"ref_id", id}, {"label", display_name(refs_, "ref_id", id)}});
    }
    choices(donor_ref_, rows, "ref_id");
  } else {
    choices(donor_ref_, refs_, "ref_id");
  }
  show_curator_fields();
}

void CatalogWorkspace::show_curator_fields() {
  const auto ref = donor_ref_->currentData().toString();
  const auto current = card_.value("reviews").toObject().value(ref).toObject();
  const auto state = current.value("decision").toString();
  decision_->setCurrentIndex(qMax(0, decision_->findData(state)));
  reason_->setText(current.value("reason").toString());
  attribution_->setText(card_.value("donors").toObject().value(slot_->currentText()).toObject()
                            .value(ref).toString());
}

QWidget* CatalogWorkspace::make_trace() {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  auto* inputs = new QHBoxLayout;
  trace_direction_ = new QComboBox(page);
  trace_direction_->setObjectName("catalogTraceDirection");
  trace_direction_->setAccessibleName(tr("Trace direction"));
  trace_direction_->addItems({tr("From asset"), tr("From reference")});
  trace_start_ = new QComboBox(page);
  trace_start_->setObjectName("catalogTraceStart");
  trace_start_->setAccessibleName(tr("Trace starting point"));
  inputs->addWidget(trace_direction_);
  inputs->addWidget(trace_start_, 1);
  layout->addLayout(inputs);
  trace_rows_ = table({tr("Evidence"), tr("Stage"), tr("Finding"), tr("SHA-256")}, "catalogTraceRows", page);
  auto* header = trace_rows_->horizontalHeader();
  header->setStretchLastSection(false);
  header->setSectionResizeMode(2, QHeaderView::Stretch);
  header->setSectionResizeMode(3, QHeaderView::Interactive);
  trace_rows_->setColumnWidth(3, 160);
  layout->addWidget(trace_rows_, 1);
  trace_detail_ = plain_label(page);
  trace_detail_->setObjectName("catalogTraceDetail");
  trace_detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  layout->addWidget(trace_detail_);
  connect(trace_rows_, &QTableWidget::currentCellChanged, this, [this](int row) {
    const auto* entry = trace_rows_->item(row, 0);
    trace_detail_->setText(entry ? entry->data(Qt::UserRole).toString() : QString{});
  });
  connect(trace_direction_, &QComboBox::currentIndexChanged, this, [this](int index) {
    choices(trace_start_, index == 0 ? cards_ : refs_, index == 0 ? "asset_id" : "ref_id");
    load_trace();
  });
  connect(trace_start_, &QComboBox::currentIndexChanged, this, [this] { load_trace(); });
  return page;
}

void CatalogWorkspace::load_trace() {
  const auto serial = ++trace_request_;
  trace_rows_->setRowCount(0);
  trace_detail_->clear();
  const auto start = trace_start_->currentData().toString();
  if (start.isEmpty()) return;
  const auto key = trace_direction_->currentIndex() == 0 ? "asset_id" : "ref_id";
  query({{"op", "trace"}, {key, start}}, [this, serial](const QJsonObject& result) {
    if (trace_request_ != serial) return;
    for (const auto& value : result.value("rows").toArray()) {
      const auto row = value.toObject();
      add_row(trace_rows_, {row.value("kind").toString(), row.value("stage").toString(),
                            row.value("label").toString(), row.value("sha256").toString()});
      const auto asset = row.value("asset_id").toString();
      const auto ref = row.value("ref_id").toString();
      const auto digest = row.value("sha256").toString();
      QStringList detail;
      if (!asset.isEmpty()) {
        QString form;
        for (const auto& c : cards_)
          if (c.toObject().value("asset_id").toString() == asset) form = c.toObject().value("form_id").toString();
        detail << tr("Asset %1 · Form %2").arg(asset, form);
      }
      if (!ref.isEmpty()) detail << tr("Reference %1").arg(ref);
      if (!digest.isEmpty()) detail << tr("SHA-256 %1").arg(digest);
      trace_rows_->item(trace_rows_->rowCount() - 1, 0)->setData(Qt::UserRole, detail.join('\n'));
    }
    if (trace_rows_->rowCount()) trace_rows_->setCurrentCell(0, 0);
  });
}

QWidget* CatalogWorkspace::make_seed() {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  auto* toolbar = new QHBoxLayout;
  seed_counts_ = plain_label(page);
  seed_counts_->setObjectName("catalogSeedCounts");
  toolbar->addWidget(seed_counts_, 1);
  auto* refresh = button(tr("Refresh matches"), "catalogRefreshSeed", page);
  toolbar->addWidget(refresh);
  layout->addLayout(toolbar);
  seed_rows_ = table({tr("Candidate"), tr("Match"), tr("References")}, "catalogSeedRows", page);
  layout->addWidget(seed_rows_, 1);
  connect(refresh, &QPushButton::clicked, this, &CatalogWorkspace::load_seed);
  return page;
}

void CatalogWorkspace::load_seed() {
  const auto serial = ++seed_request_;
  seed_counts_->clear();
  seed_rows_->setRowCount(0);
  query({{"op", "seed-preview"}}, [this, serial](const QJsonObject& result) {
    if (serial != seed_request_) return;
    const auto counts = result.value("counts").toObject();
    seed_counts_->setText(tr("%1 exact · %2 ambiguous · %3 missing")
                              .arg(counts.value("exact").toInt())
                              .arg(counts.value("ambiguous").toInt())
                              .arg(counts.value("missing").toInt()));
    seed_rows_->setRowCount(0);
    for (const auto& value : result.value("rows").toArray()) {
      const auto row = value.toObject();
      QStringList matches;
      for (const auto& value : row.value("matches").toArray()) {
        const auto id = value.toString();
        matches.append(tr("%1 (%2)").arg(display_name(refs_, "ref_id", id), id));
      }
      add_row(seed_rows_, {row.value("label").toString(), row.value("status").toString(), matches.join(", ")});
    }
  });
}

void CatalogWorkspace::clear_reports() {
  discovery_->invalidate();
  ++trace_request_;
  ++seed_request_;
  trace_rows_->setRowCount(0);
  trace_detail_->clear();
  seed_rows_->setRowCount(0);
  seed_counts_->clear();
}

void CatalogWorkspace::refresh_visible_report() {
  if (pages_->currentWidget() == discovery_) discovery_->search();
  if (pages_->currentIndex() == 2) load_trace();
  if (pages_->currentIndex() == 3) load_seed();
}

}  // namespace rp::dashboard::private_catalog
