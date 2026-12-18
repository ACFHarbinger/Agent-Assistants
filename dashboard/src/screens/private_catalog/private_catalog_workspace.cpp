#include "private_catalog_workspace.hpp"
#include "library_page.hpp"

#include "private_catalog_controls.hpp"
#include "private_catalog_discovery.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QInputDialog>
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

// A 409 means another process holds the catalog: nothing was wrong with what was entered.
QString refusal(const ApiResponse& response, const QString& otherwise) {
  return response.status == 409
             ? QWidget::tr("Not saved: another process is writing to the catalog. Try again shortly.")
             : otherwise;
}
}  // namespace

CatalogWorkspace::CatalogWorkspace(Fetch fetch, QWidget* parent, bool personal)
    : QWidget(parent), fetch_(std::move(fetch)) {
  setObjectName("catalogSession");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  pages_ = new QTabWidget(this);
  pages_->setObjectName("catalogPages");
  library_ = new LibraryPage(fetch_, make_references(personal), personal, pages_);
  pages_->addTab(library_, tr("References"));
  library_->unlinkReference = [this](QString listing, QString ref) {
    mutate({{"op", "unlink-ref"}, {"listing", listing}, {"ref_id", ref}},
           [this] { load_overview(ref_id()); });
  };
  library_->deleteReference = [this, personal](QString id, QWidget* host) {
    confirmDeleteReference(id, host, personal);
  };
  library_->write = [this](const QJsonObject& request) {
    if (writing_) return;
    writing_ = true;
    setEnabled(false);
    const bool game = request["op"] == "save-game-character" || request["op"] == "save-game-asset" ||
                      request["op"] == "edit-inspiration-role";
    const bool tagging = request["op"] == "add-library-tag";
    const bool importing = request.value("op") == "import-listings";
    const bool adding = request.value("op") == "add-episodes";
    const bool linking = request.value("op") == "add-images";
    const auto resetKind = request["op"] == "reset-listings" ? request["kind"].toString() : QString{};
    if (!resetKind.isEmpty())
      message_->setText(request["backup"].toBool() ? tr("Backing up before deletion…") : tr("Deleting entries…"));
    else
      message_->setText(importing ? tr("Importing series…") : adding ? tr("Adding episodes…")
                        : linking ? tr("Adding images…") : tr("Saving…"));
    const auto deleted = request.value("op") == "delete-listing" ? request["id"].toString() : QString{};
    fetch_("query", request, [this, game, tagging, importing, adding, linking, deleted, resetKind](const ApiResponse& response) {
      const auto result = response.json.object();
      const auto id = result.value("id").toString();
      if (!response.ok || (id.isEmpty() && !result.value("ok").toBool() && !(game && result.contains("role")))) {
        writing_ = false;
        setEnabled(true);
        if (!resetKind.isEmpty()) {
          message_->setText(refusal(response, tr("Reset could not be confirmed. Reopen the catalog to check its state before retrying.")));
          return;
        }
        message_->setText(refusal(response, tagging ? tr("Could not save this category or tag.") : importing ? tr("Import failed. Check the selected series and metadata.")
                                    : adding ? tr("Could not add these episode files. Check for episode numbers already used by this series.")
                                    : linking ? tr("Could not add these images.")
                                    : tr("Could not save this listing. Check the fields and linked items.")));
        return;
      }
      auto notice = tagging ? tr("Tag library updated.") : importing
          ? tr("Imported %1 series · skipped %2 existing").arg(result["imported"].toInt())
                                                         .arg(result["skipped"].toInt())
          : adding ? tr("Added %1 episode files · skipped %2 already registered").arg(result["added"].toInt())
                                                                                .arg(result["skipped"].toInt())
          : tr("Changes saved.");
      if (linking) {
        notice = tr("Linked %1 images").arg(result["linked"].toInt());
        if (result["existing"].toInt()) notice += tr(" · %1 already linked").arg(result["existing"].toInt());
        if (result["skipped"].toInt())
          notice += tr(" · %1 skipped (only PNG or JPEG files up to 24 MB can be added)").arg(result["skipped"].toInt());
      }
      if (!resetKind.isEmpty()) {
        notice = tr("Deleted %1 entries.").arg(result["deleted"].toInt());
        const auto backup = result["backup"].toString();
        if (!backup.isEmpty()) notice += tr(" Backup saved — %1").arg(backup);
      }
      ++overview_request_;
      fetch_("query", {{"op", "overview"}}, [this, game, tagging, linking, id, notice, deleted, resetKind](const ApiResponse& refreshed) {
        writing_ = false;
        setEnabled(true);
        const auto rows = refreshed.json.object().value("listings");
        if (!refreshed.ok || !rows.isArray()) {
          library_->setEnabled(false);
          message_->setText(notice + tr(" Reopen the catalog to refresh the listings."));
          return;
        }
        if (!game && !tagging) library_->saved(id, deleted, resetKind);
        // New images are new reference records. Populating from the cached list would leave
        // them out of Select References, where pressing OK would then unlink them.
        if (linking)
          apply_overview(refreshed.json.object());
        else
          library_->populate(rows.toArray(), refs_, refreshed.json.object()["tag_library"].toObject());
        if (!linking) library_->populateGames(refreshed.json.object(), game ? id : QString{});
        message_->setText(notice);
      });
    });
  };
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
        library_->showRecords();
        pages_->setCurrentIndex(0);
        break;
      }
    }
  }, pages_);
  pages_->addTab(discovery_, tr("Discovery"));
  root->addWidget(pages_, 1);
  message_ = plain_label(this);
  message_->setObjectName("catalogNotice");
  message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  message_->setWordWrap(true);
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
      message_->setText(
          refusal(r, tr("Changes could not be saved. Check the selection and required fields.")));
      return;
    }
    ++overview_request_;
    clear_reports();
    const auto result = r.json.object();
    message_->setText(tr("Changes saved."));
    if (result.contains("removed"))
      diskNotice_ = tr("Reference deleted. Files removed from disk: %1 · skipped: %2")
                        .arg(result["removed"].toInt()).arg(result["skipped"].toInt());
    refresh();
  });
}

void CatalogWorkspace::load_overview(const QString& selected_ref) {
  const auto serial = ++overview_request_;
  query({{"op", "overview"}}, [this, serial, selected_ref](const QJsonObject& overview) {
    if (serial == overview_request_) apply_overview(overview, selected_ref);
  });
}

void CatalogWorkspace::apply_overview(const QJsonObject& overview, const QString& selected_ref) {
  loading_choices_ = true;
  refs_ = overview.value("refs").toArray();
  library_->populate(overview.value("listings").toArray(), refs_, overview["tag_library"].toObject());
  library_->populateGames(overview);
  cards_ = overview.value("cards").toArray();
  discovery_->set_choices(refs_, cards_, overview.value("hybrid_available").toBool());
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
  if (!diskNotice_.isEmpty()) {
    message_->setText(std::exchange(diskNotice_, QString{}));
    return;
  }
  const auto counts = overview.value("counts").toObject();
  message_->setText(tr("%1 cards · %2 decisions · %3 distinctions")
                        .arg(counts.value("cards").toInt())
                        .arg(counts.value("decisions").toInt())
                        .arg(counts.value("distinctions").toInt()));
}

void CatalogWorkspace::add_reference() {
  auto* prompt = new QInputDialog(this);
  prompt->setWindowModality(Qt::WindowModal);
  prompt->setWindowTitle(tr("Add reference"));
  prompt->setLabelText(tr("Reference label"));
  prompt->setAttribute(Qt::WA_DeleteOnClose);
  connect(prompt, &QInputDialog::textValueSelected, this, [this](const QString& name) {
    const auto label = name.trimmed();
    if (writing_ || label.isEmpty()) return;
    writing_ = true;
    setEnabled(false);
    fetch_("query", {{"op", "put-ref"}, {"label", label}}, [this](const ApiResponse& r) {
      writing_ = false;
      setEnabled(true);
      const auto id = r.json.object().value("ref_id").toString();
      if (!r.ok || id.isEmpty()) {
        message_->setText(refusal(r, tr("The reference could not be added.")));
        return;
      }
      load_overview(id);
    });
  });
  prompt->open();
}

QWidget* CatalogWorkspace::make_references(bool personal) {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  if (personal) {
    auto* add = button(tr("Add reference…"), "catalogAddReference", page);
    layout->addWidget(add, 0, Qt::AlignLeft);
    connect(add, &QPushButton::clicked, this, &CatalogWorkspace::add_reference);
  }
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
  preview_->setAccessibleName(tr("Reference preview"));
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
  connect(remove, &QPushButton::clicked, this, [this, personal] {
    confirmDeleteReference(ref_id(), this, personal);
  });
  return page;
}

void CatalogWorkspace::confirmDeleteReference(const QString& id, QWidget* host, bool personal) {
  if (id.isEmpty()) return;
  auto* confirm = new QMessageBox(QMessageBox::Warning, tr("Delete reference"),
      tr("Delete “%1” from the entire catalog?").arg(display_name(refs_, "ref_id", id)),
      QMessageBox::Yes | QMessageBox::Cancel, host);
  confirm->setTextFormat(Qt::PlainText);
  confirm->setInformativeText(tr("All entries will lose this image, including covers. Its notes and "
                                 "reviews will also be deleted. This cannot be undone."));
  if (personal) {
    auto* disk = new QCheckBox(tr("Also permanently delete verified, unshared files from disk"));
    disk->setObjectName("libraryDeleteFiles");
    disk->setToolTip(tr("Deletes all eligible copies in reference volumes. Imported originals outside the library are kept."));
    confirm->setCheckBox(disk);
  }
  confirm->button(QMessageBox::Yes)->setText(tr("Delete everywhere"));
  confirm->setDefaultButton(QMessageBox::Cancel);
  confirm->setAttribute(Qt::WA_DeleteOnClose);
  connect(confirm, &QMessageBox::finished, this, [this, id, confirm](int result) {
    if (result != QMessageBox::Yes) return;
    QJsonObject request{{"op", "delete-ref"}, {"ref_id", id}};
    if (confirm->checkBox() && confirm->checkBox()->isChecked()) request.insert("delete_files", true);
    mutate(request, [this, id] {
      drafts_.remove(id);
      for (const auto& card : cards_) {
        const CardKey key{card.toObject().value("asset_id").toString(), id};
        review_drafts_.remove(key);
        donor_drafts_.remove(key);
      }
      references_->setCurrentRow(-1);
      load_overview();
    });
  });
  confirm->open();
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
  form_id_ = plain_label(card_fields_);
  form_id_->setObjectName("catalogFormId");
  fields->addWidget(form_id_);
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
  revert_donor_ = button(tr("Revert edits"), "catalogRevertDonor", evidence);
  donor_actions->addWidget(revert_donor_);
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
  revert_review_ = button(tr("Revert edits"), "catalogRevertDecision", evidence);
  decision_actions->addWidget(revert_review_);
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
  revert_pair_ = button(tr("Revert edits"), "catalogRevertDistinction", compare);
  distinction_actions->addWidget(revert_pair_);
  distinction_actions->addWidget(clear_pair);
  distinction_actions->addStretch();
  pairs->addRow(QString{}, distinction_actions);
  card_tabs_->addTab(compare, tr("Pair distinctions"));
  card_tabs_->addTab(make_review_queue(), tr("Review queue"));

  card_fields_->setEnabled(false);
  connect(card_choice_, &QComboBox::currentIndexChanged, this, [this] { if (!loading_choices_) load_card(); });
  connect(donor_ref_, &QComboBox::currentIndexChanged, this, [this] { show_curator_fields(); });
  connect(slot_, &QComboBox::currentTextChanged, this, &CatalogWorkspace::show_attribution);
  connect(other_, &QComboBox::currentIndexChanged, this, &CatalogWorkspace::show_distinction);
  connect(decision_, &QComboBox::currentIndexChanged, this, &CatalogWorkspace::update_card_drafts);
  for (auto* field : {reason_, attribution_, distinction_})
    connect(field, &QLineEdit::textChanged, this, &CatalogWorkspace::update_card_drafts);
  connect(revert_donor_, &QPushButton::clicked, this, [this] {
    donor_drafts_[review_key()].remove(slot_->currentText().trimmed());
    show_attribution();
  });
  connect(revert_review_, &QPushButton::clicked, this, [this] {
    review_drafts_.remove(review_key());
    show_curator_fields();
  });
  connect(revert_pair_, &QPushButton::clicked, this, [this] {
    pair_drafts_.remove(pair_key());
    show_distinction();
  });

  auto store_donor = [this](bool remove) {
    const auto ref = donor_ref_->currentData().toString();
    const auto slot = slot_->currentText().trimmed();
    if (ref.isEmpty() || slot.isEmpty() || (!remove && attribution_->text().trimmed().isEmpty())) return;
    // The domain replaces one complete slot. Preserve other donors in it.
    auto donors = card_.value("donors").toObject().value(slot).toObject();
    if (remove) donors.remove(ref); else donors.insert(ref, attribution_->text());
    mutate({{"op", "set-donors"}, {"asset_id", card_choice_->currentData().toString()},
            {"slot", slot}, {"attributions", donors}}, [this, key = review_key(), slot] {
      donor_drafts_[key].remove(slot);
      load_card();
    });
  };
  connect(save_donor, &QPushButton::clicked, this, [store_donor] { store_donor(false); });
  connect(clear_donor, &QPushButton::clicked, this, [store_donor] { store_donor(true); });
  auto store_review = [this](bool remove) {
    const auto ref = donor_ref_->currentData().toString();
    const auto decision = decision_->currentData().toString();
    if (ref.isEmpty() || (!remove && (decision.isEmpty() || reason_->text().trimmed().isEmpty()))) return;
    mutate({{"op", "review"}, {"asset_id", card_choice_->currentData().toString()}, {"ref_id", ref},
            {"decision", remove ? QJsonValue::Null : QJsonValue(decision)},
            {"reason", reason_->text()}}, [this, key = review_key()] {
      review_drafts_.remove(key);
      load_card();
    });
  };
  connect(save_decision, &QPushButton::clicked, this, [store_review] { store_review(false); });
  connect(clear_decision, &QPushButton::clicked, this, [store_review] { store_review(true); });
  auto store_pair = [this](bool remove) {
    const auto other = other_->currentData().toString();
    if (other.isEmpty() || (!remove && distinction_->text().trimmed().isEmpty())) return;
    mutate({{"op", "distinguish"}, {"asset_id", card_choice_->currentData().toString()},
            {"other_asset_id", other}, {"note", remove ? QJsonValue::Null : QJsonValue(distinction_->text())}},
           [this, key = pair_key()] {
             pair_drafts_.remove(key);
             load_card();
           });
  };
  connect(save_pair, &QPushButton::clicked, this, [store_pair] { store_pair(false); });
  connect(clear_pair, &QPushButton::clicked, this, [store_pair] { store_pair(true); });
  return page;
}

QWidget* CatalogWorkspace::make_review_queue() {
  auto* page = new QWidget(card_tabs_);
  auto* layout = new QVBoxLayout(page);
  queue_totals_ = plain_label(page);
  queue_totals_->setObjectName("catalogQueueTotals");
  layout->addWidget(queue_totals_);
  auto* tools = new QHBoxLayout;
  queue_filter_ = new QComboBox(page);
  queue_filter_->setObjectName("catalogQueueFilter");
  queue_filter_->setAccessibleName(tr("Filter by saved decision"));
  queue_filter_->addItem(tr("All references"), "all");
  queue_filter_->addItem(tr("Undecided"), QString{});
  queue_filter_->addItem(tr("On hold"), "hold");
  queue_filter_->addItem(tr("Accepted"), "accept");
  queue_filter_->addItem(tr("Passed"), "pass");
  tools->addWidget(queue_filter_);
  tools->addStretch();
  queue_open_ = button(tr("Open review"), "catalogQueueOpen", page);
  tools->addWidget(queue_open_);
  layout->addLayout(tools);
  queue_rows_ = table({tr("Reference"), tr("Decision"), tr("Reason")}, "catalogQueueRows", page);
  queue_rows_->setAccessibleName(tr("Saved reviews for the selected card"));
  queue_rows_->setSelectionMode(QAbstractItemView::SingleSelection);
  queue_rows_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
  queue_rows_->setColumnWidth(0, 205);
  layout->addWidget(queue_rows_, 1);
  connect(queue_filter_, &QComboBox::currentIndexChanged, this, &CatalogWorkspace::refresh_review_queue);
  connect(queue_open_, &QPushButton::clicked, this, &CatalogWorkspace::open_queued_review);
  connect(queue_rows_, &QTableWidget::cellActivated, this, &CatalogWorkspace::open_queued_review);
  return page;
}

void CatalogWorkspace::refresh_review_queue() {
  const auto* previous = queue_rows_->item(queue_rows_->currentRow(), 0);
  const auto held = previous ? previous->data(Qt::UserRole).toString() : QString{};
  queue_rows_->setRowCount(0);
  queue_totals_->clear();
  queue_open_->setEnabled(false);
  if (card_.isEmpty()) return;

  // Include all attributions, even when the candidate list hides passed copies.
  const auto reviews = card_.value("reviews").toObject();
  const auto filter = queue_filter_->currentData().toString();
  QHash<QString, int> counts;
  int select = 0;
  for (const auto& value : refs_) {
    const auto ref = value.toObject();
    const auto id = ref.value("ref_id").toString();
    const auto review = reviews.value(id).toObject();
    const auto state = review.value("decision").toString();
    ++counts[state];
    if (filter != "all" && filter != state) continue;
    const auto row = queue_rows_->rowCount();
    if (id == held) select = row;
    add_row(queue_rows_, {ref.value("label").toString(id), queue_filter_->itemText(queue_filter_->findData(state)),
                          review.value("reason").toString()});
    queue_rows_->item(row, 0)->setData(Qt::UserRole, id);
  }
  queue_totals_->setText(tr("%1 of %2 shown   ·   %3 undecided   ·   %4 on hold   ·   %5 accepted   ·   %6 passed")
                             .arg(queue_rows_->rowCount()).arg(refs_.size()).arg(counts.value(QString{}))
                             .arg(counts.value("hold")).arg(counts.value("accept")).arg(counts.value("pass")));
  if (queue_rows_->rowCount()) {
    queue_rows_->resizeRowsToContents();
    queue_rows_->setCurrentCell(select, 0);
    queue_open_->setEnabled(true);
  }
}

void CatalogWorkspace::open_queued_review() {
  const auto* item = queue_rows_->item(queue_rows_->currentRow(), 0);
  if (!item || !card_fields_->isEnabled()) return;
  const auto target = item->data(Qt::UserRole).toString();
  if (donor_ref_->findData(target) < 0) candidates_only_->setChecked(false);
  donor_ref_->setCurrentIndex(donor_ref_->findData(target));
  card_tabs_->setCurrentIndex(0);
  decision_->setFocus();
}

void CatalogWorkspace::load_card(const QString& selected_ref) {
  const auto serial = ++card_request_;
  const auto asset = card_choice_->currentData().toString();
  card_fields_->setEnabled(false);
  card_ = {};
  refresh_review_queue();
  show_curator_fields();
  show_distinction();
  form_id_->clear();
  if (asset.isEmpty()) return;
  query({{"op", "card"}, {"asset_id", asset}}, [this, serial, asset, selected_ref](const QJsonObject& row) {
    if (serial != card_request_) return;
    card_ = row;
    refresh_review_queue();
    for (const auto& value : cards_) {
      const auto card = value.toObject();
      if (card.value("asset_id").toString() == asset) {
        form_id_->setText(tr("Form %1").arg(card.value("form_id").toString()));
        break;
      }
    }
    const auto old_slot = slot_->currentText();
    auto donor_slots = card_.value("donors").toObject().keys();
    for (auto it = donor_drafts_.cbegin(); it != donor_drafts_.cend(); ++it) {
      if (it.key().first == asset) donor_slots.append(it.value().keys());
    }
    donor_slots.removeDuplicates();
    {
      const QSignalBlocker block(slot_);
      slot_->clear();
      slot_->addItems(donor_slots);
      if (donor_slots.contains(old_slot)) slot_->setCurrentText(old_slot);
    }
    choices(other_, cards_, "asset_id", asset);
    show_distinction();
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

CatalogWorkspace::CardKey CatalogWorkspace::review_key() const {
  return {card_.value("asset_id").toString(), donor_ref_->currentData().toString()};
}

CatalogWorkspace::CardKey CatalogWorkspace::pair_key() const {
  const auto asset = card_.value("asset_id").toString();
  const auto other = other_->currentData().toString();
  return asset < other ? CardKey{asset, other} : CardKey{other, asset};
}

void CatalogWorkspace::show_curator_fields() {
  const QSignalBlocker decide(decision_), explain(reason_);
  const auto key = review_key();
  const auto saved = card_.value("reviews").toObject().value(key.second).toObject();
  const auto value = review_drafts_.value(key, {saved.value("decision").toString(), saved.value("reason").toString()});
  decision_->setCurrentIndex(qMax(0, decision_->findData(value.decision)));
  reason_->setText(value.reason);
  revert_review_->setEnabled(review_drafts_.contains(key));
  show_attribution();
}

void CatalogWorkspace::show_attribution() {
  const QSignalBlocker block(attribution_);
  const auto key = review_key();
  const auto slot = slot_->currentText().trimmed();
  const auto saved = card_.value("donors").toObject().value(slot).toObject().value(key.second).toString();
  const auto edits = donor_drafts_.value(key);
  attribution_->setText(edits.value(slot, saved));
  revert_donor_->setEnabled(edits.contains(slot));
}

void CatalogWorkspace::show_distinction() {
  const QSignalBlocker block(distinction_);
  const auto saved = card_.value("distinctions").toObject().value(other_->currentData().toString()).toString();
  distinction_->setText(pair_drafts_.value(pair_key(), saved));
  revert_pair_->setEnabled(pair_drafts_.contains(pair_key()));
}

// Each save replaces only its own field group. Keep other edits until saved,
// reverted, or destroyed with the unlocked workspace.
void CatalogWorkspace::update_card_drafts() {
  if (!card_fields_->isEnabled() || card_.isEmpty()) return;
  const auto key = review_key();
  if (!key.second.isEmpty()) {
    const auto saved = card_.value("reviews").toObject().value(key.second).toObject();
    const ReviewDraft draft{decision_->currentData().toString(), reason_->text()};
    const bool dirty = draft.decision != saved.value("decision").toString() ||
                       draft.reason != saved.value("reason").toString();
    if (dirty) review_drafts_.insert(key, draft);
    else review_drafts_.remove(key);
    revert_review_->setEnabled(dirty);

    const auto slot = slot_->currentText().trimmed();
    const auto donor = card_.value("donors").toObject().value(slot).toObject().value(key.second).toString();
    if (attribution_->text() != donor) donor_drafts_[key].insert(slot, attribution_->text());
    else donor_drafts_[key].remove(slot);
    revert_donor_->setEnabled(attribution_->text() != donor);
  }
  const auto other = other_->currentData().toString();
  const auto saved = card_.value("distinctions").toObject().value(other).toString();
  if (!other.isEmpty() && distinction_->text() != saved) pair_drafts_.insert(pair_key(), distinction_->text());
  else pair_drafts_.remove(pair_key());
  revert_pair_->setEnabled(pair_drafts_.contains(pair_key()));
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
