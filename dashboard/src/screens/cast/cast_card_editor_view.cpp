#include "screens/cast/cast_card_editor_view.hpp"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <limits>
#include <map>

#include "screens/cast/cast_widgets.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::cast {
namespace {

constexpr int kPathRole = Qt::UserRole + 2;
constexpr int kCategoryRole = Qt::UserRole + 3;
constexpr int kFolderRole = Qt::UserRole + 4;

class NoWheelSpinBox : public QSpinBox {
 public:
  explicit NoWheelSpinBox(QWidget* parent = nullptr) : QSpinBox(parent) {
    setFocusPolicy(Qt::StrongFocus);
  }

 protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

class NoWheelDoubleSpinBox : public QDoubleSpinBox {
 public:
  explicit NoWheelDoubleSpinBox(QWidget* parent = nullptr) : QDoubleSpinBox(parent) {
    setFocusPolicy(Qt::StrongFocus);
  }

 protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

QString pretty_label(const QString& key) {
  QString out = key;
  out.replace(QLatin1Char('_'), QLatin1Char(' '));
  if (!out.isEmpty()) out[0] = out[0].toUpper();
  return out;
}

QString folder_display(const QString& folder) {
  if (folder.isEmpty()) return QStringLiteral("(root)");
  return folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
}

int folder_sort_rank(const QString& folder) {
  static const QStringList kOrder = {
      QStringLiteral("playable"), QStringLiteral("elites"), QStringLiteral("bosses"),
      QStringLiteral("figures"),  QStringLiteral("annex_staff"),
  };
  QString clean = folder;
  if (clean.endsWith(QLatin1Char('/'))) clean.chop(1);
  const int idx = static_cast<int>(kOrder.indexOf(clean));
  return idx >= 0 ? idx : 100;
}

bool schema_allows_null(const QJsonObject& schema) {
  if (schema.value(QStringLiteral("x-resolved-nullable")).toBool()) return true;
  const QJsonValue type_val = schema.value(QStringLiteral("type"));
  if (type_val.isString() && type_val.toString() == QStringLiteral("null")) return true;
  if (type_val.isArray()) {
    for (const QJsonValue& v : type_val.toArray()) {
      if (v.toString() == QStringLiteral("null")) return true;
    }
  }
  const QJsonValue enum_val = schema.value(QStringLiteral("enum"));
  if (enum_val.isArray()) {
    for (const QJsonValue& v : enum_val.toArray()) {
      if (v.isNull()) return true;
    }
  }
  return false;
}

QString schema_primary_type(const QJsonObject& schema) {
  if (schema.contains(QStringLiteral("const"))) return QStringLiteral("const");
  if (schema.contains(QStringLiteral("enum"))) return QStringLiteral("enum");
  const QJsonValue type_val = schema.value(QStringLiteral("type"));
  if (type_val.isString()) return type_val.toString();
  if (type_val.isArray()) {
    for (const QJsonValue& v : type_val.toArray()) {
      const QString s = v.toString();
      if (!s.isEmpty() && s != QStringLiteral("null")) return s;
    }
  }
  if (schema.contains(QStringLiteral("properties"))) return QStringLiteral("object");
  if (schema.contains(QStringLiteral("items"))) return QStringLiteral("array");
  return QStringLiteral("string");
}

QStringList string_list_from_json(const QJsonArray& arr) {
  QStringList out;
  for (const QJsonValue& v : arr) {
    if (v.isString()) out << v.toString();
  }
  return out;
}

bool json_values_equal(const QJsonValue& a, const QJsonValue& b) {
  if (a.type() != b.type()) {
    if (a.isDouble() && b.isDouble()) return a.toDouble() == b.toDouble();
    return false;
  }
  return a == b;
}

QString json_value_label(const QJsonValue& v) {
  if (v.isNull() || v.isUndefined()) return QStringLiteral("(TBD / null)");
  if (v.isString()) return v.toString();
  if (v.isBool()) return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
  if (v.isDouble()) {
    const double d = v.toDouble();
    if (d == static_cast<int>(d)) return QString::number(static_cast<int>(d));
    return QString::number(d);
  }
  return QString::fromUtf8(
      QJsonDocument(v.isObject() ? v.toObject() : QJsonObject()).toJson(QJsonDocument::Compact));
}

QStringList ordered_keys(const QJsonObject& obj, const QStringList& preferred) {
  QStringList out;
  QSet<QString> seen;
  for (const QString& key : preferred) {
    if (obj.contains(key) && !seen.contains(key)) {
      out << key;
      seen.insert(key);
    }
  }
  QStringList rest = obj.keys();
  rest.sort();
  for (const QString& key : rest) {
    if (!seen.contains(key)) {
      out << key;
      seen.insert(key);
    }
  }
  return out;
}

bool is_multiline_string_field(const QStringList& path) {
  if (path.isEmpty()) return false;
  const QString leaf = path.last();
  if (path.size() >= 2 && path.first() == QStringLiteral("physical")) return true;
  if (path.size() >= 2 && path.first() == QStringLiteral("psych")) return true;
  return leaf == QStringLiteral("species_note") || leaf == QStringLiteral("preference") ||
         leaf == QStringLiteral("location") || leaf == QStringLiteral("role");
}

bool is_tag_like_string_array(const QJsonObject& item_schema) {
  return item_schema.contains(QStringLiteral("enum")) ||
         item_schema.contains(QStringLiteral("pattern"));
}

QStringList top_level_identity_order() {
  return {
      QStringLiteral("version"),      QStringLiteral("id"),
      QStringLiteral("name"),         QStringLiteral("alias"),
      QStringLiteral("aliases"),      QStringLiteral("category"),
      QStringLiteral("squad"),        QStringLiteral("faction"),
      QStringLiteral("species"),      QStringLiteral("species_note"),
      QStringLiteral("age"),          QStringLiteral("apparent_age"),
      QStringLiteral("true_age"),     QStringLiteral("role"),
      QStringLiteral("location"),     QStringLiteral("wing"),
      QStringLiteral("wing_level"),   QStringLiteral("status"),
      QStringLiteral("open"),
  };
}

QStringList top_level_section_order() {
  return {
      QStringLiteral("physical"),    QStringLiteral("stats"),
      QStringLiteral("personality"), QStringLiteral("preferences"),
      QStringLiteral("abilities"),   QStringLiteral("psych"),
      QStringLiteral("voice"),       QStringLiteral("romance"),
      QStringLiteral("relations"),   QStringLiteral("art"),
      QStringLiteral("forms"),
  };
}

// The edits of `mine` against `base`, carried onto `theirs`. Mappings merge key by key; any
// other value that was edited is taken whole.
QJsonObject carry_edits(const QJsonObject& base, const QJsonObject& mine,
                        const QJsonObject& theirs) {
  QJsonObject out = theirs;
  QStringList keys = base.keys() + mine.keys();
  keys.removeDuplicates();
  for (const QString& key : keys) {
    const QJsonValue before = base.value(key);
    const QJsonValue after = mine.value(key);
    if (before == after) continue;
    if (before.isObject() && after.isObject() && theirs.value(key).isObject()) {
      const QJsonObject there = theirs.value(key).toObject();
      out.insert(key, carry_edits(before.toObject(), after.toObject(), there));
    } else if (after.isUndefined()) {
      out.remove(key);
    } else {
      out.insert(key, after);
    }
  }
  return out;
}

}  // namespace

CardEditorView::CardEditorView(QWidget* parent) : ViewBase(parent) {
  setObjectName(QStringLiteral("cast_card_editor_view"));
  confirm_ = [this](const QString& question) {
    return QMessageBox::question(this, QStringLiteral("Unsaved changes"), question,
                                 QMessageBox::Discard | QMessageBox::Cancel,
                                 QMessageBox::Cancel) == QMessageBox::Discard;
  };
  build_ui();
  update_actions();
}

void CardEditorView::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, nullptr, {"0", "space_xs", "0", "0"});

  h_splitter_ = new QSplitter(Qt::Horizontal, this);
  h_splitter_->setChildrenCollapsible(false);

  // Left pane: filter input + folder-grouped card tree.
  auto* left = new QWidget(h_splitter_);
  left->setMinimumWidth(180);
  auto* left_layout = new QVBoxLayout(left);
  ui::theme_gaps(left, left_layout, "space_sm", {"0", "0", "space_xs", "0"});

  filter_edit_ = new QLineEdit(left);
  filter_edit_->setObjectName(QStringLiteral("card_editor_filter"));
  filter_edit_->setAccessibleName(QStringLiteral("Filter cards"));
  filter_edit_->setPlaceholderText(QStringLiteral("Filter cards..."));
  filter_edit_->setClearButtonEnabled(true);
  left_layout->addWidget(filter_edit_);

  card_tree_ = new QTreeWidget(left);
  card_tree_->setObjectName(QStringLiteral("card_editor_tree"));
  card_tree_->setAccessibleName(QStringLiteral("Character cards"));
  card_tree_->setHeaderHidden(true);
  card_tree_->setRootIsDecorated(true);
  card_tree_->setIndentation(14);
  card_tree_->setSelectionMode(QAbstractItemView::SingleSelection);
  left_layout->addWidget(card_tree_, 1);

  connect(filter_edit_, &QLineEdit::textChanged, this, [this]() { apply_filter(); });
  connect(card_tree_, &QTreeWidget::currentItemChanged, this,
          [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            if (!current) return;
            const QString path = current->data(0, kPathRole).toString();
            if (path.isEmpty()) return;
            open_card(path, current->data(0, kIdRole).toString());
          });

  // Right pane: top action bar + vertical splitter (schema form / errors + diff).
  auto* right = new QWidget(h_splitter_);
  right->setMinimumWidth(320);
  auto* right_layout = new QVBoxLayout(right);
  ui::theme_gaps(right, right_layout, "space_sm", {"space_xs", "0", "0", "0"});

  auto* top_bar = new QHBoxLayout();
  ui::theme_gaps(right, top_bar, "space_md", {"0"});

  path_label_ = heading(QStringLiteral("No card selected"), right);
  path_label_->setObjectName(QStringLiteral("card_editor_path"));
  path_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  top_bar->addWidget(path_label_, 1);

  status_label_ = muted_label(QStringLiteral("Select a card to edit"), right);
  status_label_->setObjectName(QStringLiteral("card_editor_status"));
  status_label_->setWordWrap(false);
  top_bar->addWidget(status_label_);

  diff_btn_ = new QPushButton(QStringLiteral("Preview Diff"), right);
  diff_btn_->setObjectName(QStringLiteral("card_editor_diff_btn"));
  diff_btn_->setAccessibleName(QStringLiteral("Preview diff"));
  save_btn_ = new QPushButton(QStringLiteral("Save Card"), right);
  save_btn_->setObjectName(QStringLiteral("card_editor_save_btn"));
  save_btn_->setAccessibleName(QStringLiteral("Save card"));
  revert_btn_ = new QPushButton(QStringLiteral("Revert"), right);
  revert_btn_->setObjectName(QStringLiteral("card_editor_revert_btn"));
  revert_btn_->setAccessibleName(QStringLiteral("Revert card edits"));

  top_bar->addWidget(diff_btn_);
  top_bar->addWidget(save_btn_);
  top_bar->addWidget(revert_btn_);
  right_layout->addLayout(top_bar);

  connect(diff_btn_, &QPushButton::clicked, this, [this]() { request_diff(); });
  connect(save_btn_, &QPushButton::clicked, this, [this]() { request_save(); });
  connect(revert_btn_, &QPushButton::clicked, this, [this]() { revert_edits(); });

  v_splitter_ = new QSplitter(Qt::Vertical, right);
  v_splitter_->setChildrenCollapsible(false);

  form_host_ = new QWidget();
  auto* placeholder_layout = new QVBoxLayout(form_host_);
  placeholder_layout->addWidget(
      muted_label(QStringLiteral("Pick a character card on the left to load its schema form."),
                  form_host_));
  placeholder_layout->addStretch(1);

  form_scroll_ = scroll_page(form_host_, v_splitter_);
  form_scroll_->setObjectName(QStringLiteral("card_editor_scroll"));
  form_scroll_->setMinimumHeight(140);

  auto* bottom = new QWidget(v_splitter_);
  bottom->setMinimumHeight(100);
  auto* bottom_layout = new QVBoxLayout(bottom);
  ui::theme_gaps(bottom, bottom_layout, "space_xs", {"0", "space_xs", "0", "0"});

  error_list_ = new QListWidget(bottom);
  error_list_->setObjectName(QStringLiteral("card_editor_errors"));
  error_list_->setAccessibleName(QStringLiteral("Card validation errors"));
  error_list_->setWordWrap(true);
  error_list_->setMaximumHeight(110);
  error_list_->setVisible(false);
  bottom_layout->addWidget(error_list_);

  auto* diff_heading = muted_label(QStringLiteral("Unified Diff Preview"), bottom);
  diff_heading->setWordWrap(false);
  bottom_layout->addWidget(diff_heading);

  diff_viewer_ = new QPlainTextEdit(bottom);
  diff_viewer_->setObjectName(QStringLiteral("card_editor_diff"));
  diff_viewer_->setAccessibleName(QStringLiteral("Unified diff preview"));
  diff_viewer_->setReadOnly(true);
  diff_viewer_->setLineWrapMode(QPlainTextEdit::NoWrap);
  diff_viewer_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  diff_viewer_->setPlaceholderText(
      QStringLiteral("Click \"Preview Diff\" to validate and inspect YAML changes."));
  bottom_layout->addWidget(diff_viewer_, 1);

  v_splitter_->addWidget(form_scroll_);
  v_splitter_->addWidget(bottom);
  v_splitter_->setStretchFactor(0, 3);
  v_splitter_->setStretchFactor(1, 1);

  right_layout->addWidget(v_splitter_, 1);

  h_splitter_->addWidget(left);
  h_splitter_->addWidget(right);
  h_splitter_->setStretchFactor(0, 1);
  h_splitter_->setStretchFactor(1, 3);
  h_splitter_->setSizes({240, 740});

  root->addWidget(h_splitter_, 1);
}

void CardEditorView::reset_layout() {
  filter_edit_->clear();
  h_splitter_->setSizes({240, 740});
  v_splitter_->setSizes({400, 160});
}

void CardEditorView::set_selected(const QString& id) {
  selected_id_ = id;
  highlight_items(card_tree_, id);
}

void CardEditorView::set_card_list(const std::vector<CardSummary>& cards,
                                   const QJsonObject& schema) {
  cards_ = cards;
  if (!schema.isEmpty()) {
    schema_ = schema;
    defs_ = schema_.value(QStringLiteral("$defs")).toObject();
  }
  rebuild_tree();
  if (current_path_.isEmpty()) {
    set_status(QStringLiteral("%1 card(s) available").arg(cards_.size()));
  }
}

void CardEditorView::show_list_error(const QString& message) {
  set_status(QStringLiteral("Failed to load card list"));
  set_errors({message});
}

void CardEditorView::rebuild_tree() {
  const QSignalBlocker block(card_tree_);
  card_tree_->clear();

  // Group cards by folder with canonical folder ordering.
  std::map<std::pair<int, QString>, std::vector<CardSummary>> grouped;
  for (const CardSummary& card : cards_) {
    const QString key = folder_display(card.folder);
    grouped[{folder_sort_rank(card.folder), key}].push_back(card);
  }

  QTreeWidgetItem* to_select = nullptr;
  for (auto& [group_key, group_cards] : grouped) {
    std::sort(group_cards.begin(), group_cards.end(), [](const CardSummary& a, const CardSummary& b) {
      return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    auto* folder_item = new QTreeWidgetItem(card_tree_, {group_key.second});
    QFont bold = folder_item->font(0);
    bold.setBold(true);
    folder_item->setFont(0, bold);
    folder_item->setFlags(folder_item->flags() & ~Qt::ItemIsSelectable);
    folder_item->setData(0, kFolderRole, group_key.second);

    for (const CardSummary& card : group_cards) {
      QString label = card.name.isEmpty() ? card.id : card.name;
      if (!card.id.isEmpty() && card.name != card.id) {
        label += QStringLiteral(" (%1)").arg(card.id);
      }
      auto* item = new QTreeWidgetItem(folder_item, {label});
      item->setData(0, kIdRole, card.id);
      item->setData(0, kPathRole, card.path);
      item->setData(0, kCategoryRole, card.category);
      item->setData(0, kFolderRole, group_key.second);
      item->setToolTip(0, QStringLiteral("%1 [%2]").arg(card.path, card.category));
      if (!current_path_.isEmpty() && card.path == current_path_) {
        to_select = item;
      }
    }
    folder_item->setExpanded(true);
  }

  if (to_select) {
    card_tree_->setCurrentItem(to_select);
  }
  apply_filter();
  if (!selected_id_.isEmpty()) highlight_items(card_tree_, selected_id_);
}

void CardEditorView::apply_filter() {
  const QString query = filter_edit_->text().trimmed();
  for (int i = 0; i < card_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* folder_item = card_tree_->topLevelItem(i);
    int visible_children = 0;
    for (int j = 0; j < folder_item->childCount(); ++j) {
      QTreeWidgetItem* child = folder_item->child(j);
      const bool match = query.isEmpty() ||
                         child->text(0).contains(query, Qt::CaseInsensitive) ||
                         child->data(0, kIdRole).toString().contains(query, Qt::CaseInsensitive) ||
                         child->data(0, kPathRole).toString().contains(query, Qt::CaseInsensitive) ||
                         child->data(0, kCategoryRole).toString().contains(query, Qt::CaseInsensitive) ||
                         child->data(0, kFolderRole).toString().contains(query, Qt::CaseInsensitive);
      child->setHidden(!match);
      if (match) ++visible_children;
    }
    folder_item->setHidden(visible_children == 0);
  }
}

void CardEditorView::select_card_by_path(const QString& path) {
  for (int i = 0; i < card_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* folder_item = card_tree_->topLevelItem(i);
    for (int j = 0; j < folder_item->childCount(); ++j) {
      QTreeWidgetItem* child = folder_item->child(j);
      if (child->data(0, kPathRole).toString() == path) {
        card_tree_->setCurrentItem(child);
        return;
      }
    }
  }
  if (!path.isEmpty()) open_card(path, QString());
}

void CardEditorView::open_card(const QString& path, const QString& id) {
  const bool unsaved = dirty_ || !json_parse_errors_.isEmpty();
  if (path != current_path_ && unsaved &&
      !confirm_(QStringLiteral("Discard the unsaved changes to %1?").arg(current_path_))) {
    // Deferred: the tree is still in the middle of changing its selection.
    QTimer::singleShot(0, this, [this]() { select_tree_item(current_path_); });
    return;
  }
  if (!id.isEmpty()) emit character_picked(id);
  if (path == requested_path_) return;
  requested_path_ = path;
  // No typing into the old card while another one is on its way.
  form_scroll_->setEnabled(path == current_path_);
  emit card_selected(path);
}

void CardEditorView::select_tree_item(const QString& path) {
  const QSignalBlocker block(card_tree_);
  for (int i = 0; i < card_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* folder_item = card_tree_->topLevelItem(i);
    for (int j = 0; j < folder_item->childCount(); ++j) {
      if (folder_item->child(j)->data(0, kPathRole).toString() == path) {
        card_tree_->setCurrentItem(folder_item->child(j));
        return;
      }
    }
  }
}

// Read the shown card again; set_card_document keeps the unsaved edits.
void CardEditorView::reload_card() {
  if (!current_path_.isEmpty() && requested_path_ == current_path_) {
    emit card_selected(current_path_);
  }
}

void CardEditorView::set_card_document(const QString& path, const QString& id,
                                       const QString& sha256, const QJsonObject& front_matter,
                                       const QJsonObject& schema) {
  // The same card read again keeps what was not saved yet, invalid JSON text included.
  QJsonObject working = front_matter;
  QHash<QString, QString> half_typed;
  if (path == current_path_) {
    if (dirty_) {
      working = carry_edits(original_front_matter_, working_front_matter_, front_matter);
    }
    for (auto it = json_parse_errors_.cbegin(); it != json_parse_errors_.cend(); ++it) {
      if (auto* edit = qobject_cast<QPlainTextEdit*>(field_widgets_.value(it.key()))) {
        half_typed.insert(it.key(), edit->toPlainText());
      }
    }
  } else {
    notice_.clear();
  }
  current_path_ = path;
  requested_path_ = path;
  current_id_ = id;
  current_sha256_ = sha256;
  original_front_matter_ = front_matter;
  working_front_matter_ = working;
  if (!schema.isEmpty()) {
    schema_ = schema;
    defs_ = schema_.value(QStringLiteral("$defs")).toObject();
  }
  dirty_ = working != front_matter;
  json_parse_errors_.clear();
  disarm_save();
  ++document_load_;
  form_scroll_->setEnabled(true);

  path_label_->setText(path.isEmpty() ? QStringLiteral("No card selected") : path);
  path_label_->setToolTip(path);
  diff_viewer_->clear();
  clear_errors();
  rebuild_form();
  set_status(dirty_ ? QStringLiteral("Loaded (%1), unsaved edits kept").arg(sha256.left(8))
                    : QStringLiteral("Loaded (%1)").arg(sha256.left(8)));
  for (auto it = half_typed.cbegin(); it != half_typed.cend(); ++it) {
    if (auto* edit = qobject_cast<QPlainTextEdit*>(field_widgets_.value(it.key()))) {
      edit->setPlainText(it.value());
    }
  }
  if (!notice_.isEmpty()) {
    set_errors({notice_});
    set_status(QStringLiteral("Conflict: reloaded with your edits, review and save again"));
    notice_.clear();
  }
  update_actions();
}

void CardEditorView::show_card_error(const QString& message) {
  requested_path_ = current_path_;
  form_scroll_->setEnabled(true);
  set_status(QStringLiteral("Could not load card"));
  set_errors({message});
}

void CardEditorView::show_diff_result(bool valid, const QStringList& errors, bool unchanged,
                                      const QString& diff, const QString& current_sha256) {
  const bool review = review_requested_;
  disarm_save();
  if (!current_sha256.isEmpty() && current_sha256 != current_sha256_) {
    reload_after_conflict(
        QStringLiteral("Conflict: the card changed on disk since it was loaded."));
    return;
  }
  if (!valid || !errors.isEmpty()) {
    set_errors(errors.isEmpty() ? QStringList{QStringLiteral("Card failed schema validation.")}
                                : errors);
    set_status(QStringLiteral("Invalid (%1 error(s))").arg(error_list_->count()));
  } else {
    clear_errors();
    set_status(unchanged ? QStringLiteral("Valid (no changes)")
                         : QStringLiteral("Valid (unsaved changes)"));
  }
  diff_viewer_->setPlainText(unchanged && diff.isEmpty() ? QStringLiteral("No changes.") : diff);
  const bool as_shown =
      json_parse_errors_.isEmpty() && diff_front_matter_ == working_front_matter_;
  // Nothing on disk would change, so nothing is left to save.
  if (unchanged && valid && errors.isEmpty() && as_shown) {
    original_front_matter_ = working_front_matter_;
    dirty_ = false;
  }
  // Offer the write only for a valid change to exactly what the form holds now.
  if (review && valid && errors.isEmpty() && !unchanged && as_shown) {
    reviewed_sha256_ = current_sha256_;
    set_status(QStringLiteral("Review the diff, then press Confirm Save"));
  }
  update_actions();
}

bool CardEditorView::finish_save(const QString& path, const QString& new_sha256) {
  saving_path_.clear();
  update_actions();
  if (path != current_path_) return false;
  if (saving_load_ == document_load_) return true;
  // The card was left and opened again meanwhile: read it once more unless it is current.
  if (!new_sha256.isEmpty() && new_sha256 != current_sha256_) reload_card();
  return false;
}

void CardEditorView::show_save_success(const QString& new_sha256, bool unchanged,
                                       const QString& diff) {
  if (!new_sha256.isEmpty()) current_sha256_ = new_sha256;
  // Only what was sent is on disk; anything typed since is still unsaved.
  original_front_matter_ = sent_front_matter_;
  dirty_ = working_front_matter_ != original_front_matter_ || !json_parse_errors_.isEmpty();
  clear_errors();
  diff_viewer_->setPlainText(
      unchanged && diff.isEmpty() ? QStringLiteral("Saved (no changes).") : diff);
  set_status(dirty_ ? QStringLiteral("Saved (%1), later edits are unsaved")
                          .arg(current_sha256_.left(8))
                    : QStringLiteral("Saved (%1)").arg(current_sha256_.left(8)));
  update_actions();
}

void CardEditorView::show_save_invalid(const QString& message, const QStringList& errors) {
  QStringList all = errors;
  if (all.isEmpty() && !message.isEmpty()) all << message;
  if (all.isEmpty()) all << QStringLiteral("Validation failed.");
  set_errors(all);
  set_status(QStringLiteral("Save blocked — invalid (%1 error(s))").arg(all.size()));
  // Keep working_front_matter_ and dirty_ intact so user edits are never lost.
  update_actions();
}

void CardEditorView::show_save_conflict(const QString& message) {
  const QString detail =
      message.isEmpty() ? QStringLiteral("Card changed on disk since it was loaded.") : message;
  reload_after_conflict(QStringLiteral("Conflict (409): ") + detail);
}

void CardEditorView::reload_after_conflict(const QString& notice) {
  notice_ = notice;
  set_errors({notice_});
  set_status(QStringLiteral("Conflict: reload required"));
  disarm_save();
  reload_card();
}

void CardEditorView::show_action_error(const QString& message) {
  disarm_save();
  set_errors({message});
  set_status(QStringLiteral("Request failed"));
  update_actions();
}

void CardEditorView::request_diff() {
  if (current_path_.isEmpty()) return;
  if (!json_parse_errors_.isEmpty()) {
    QStringList errs;
    for (auto it = json_parse_errors_.cbegin(); it != json_parse_errors_.cend(); ++it) {
      errs << QStringLiteral("%1: invalid JSON (%2)").arg(it.key(), it.value());
    }
    set_errors(errs);
    set_status(QStringLiteral("Fix JSON syntax errors first"));
    return;
  }
  set_status(QStringLiteral("Computing diff..."));
  diff_front_matter_ = working_front_matter_;
  emit diff_requested(current_path_, working_front_matter_);
}

void CardEditorView::request_save() {
  if (current_path_.isEmpty() || !saving_path_.isEmpty()) return;
  if (!json_parse_errors_.isEmpty()) {
    QStringList errs;
    for (auto it = json_parse_errors_.cbegin(); it != json_parse_errors_.cend(); ++it) {
      errs << QStringLiteral("%1: invalid JSON (%2)").arg(it.key(), it.value());
    }
    set_errors(errs);
    set_status(QStringLiteral("Save blocked — fix JSON syntax errors"));
    return;
  }
  if (reviewed_sha256_.isEmpty()) {
    review_requested_ = true;
    request_diff();
    return;
  }
  const QString expected = reviewed_sha256_;
  disarm_save();
  saving_path_ = current_path_;
  saving_load_ = document_load_;
  sent_front_matter_ = working_front_matter_;
  set_status(QStringLiteral("Saving card..."));
  update_actions();
  emit save_requested(current_path_, sent_front_matter_, expected);
}

void CardEditorView::disarm_save() {
  review_requested_ = false;
  reviewed_sha256_.clear();
  update_actions();
}

void CardEditorView::revert_edits() {
  if (current_path_.isEmpty()) return;
  working_front_matter_ = original_front_matter_;
  dirty_ = false;
  json_parse_errors_.clear();
  diff_viewer_->clear();
  clear_errors();
  rebuild_form();
  disarm_save();
  set_status(QStringLiteral("Reverted"));
  reload_card();  // the file may have moved on since it was loaded
}

QWidget* CardEditorView::field_widget(const QString& dotted_path) const {
  return field_widgets_.value(dotted_path, nullptr);
}

QStringList CardEditorView::field_paths() const {
  QStringList out = field_widgets_.keys();
  out.sort();
  return out;
}

void CardEditorView::mark_dirty() {
  if (loading_form_) return;
  dirty_ = true;
  set_status(QStringLiteral("Modified (unsaved)"));
  disarm_save();  // the reviewed diff no longer matches the form
}

void CardEditorView::update_actions() {
  const bool idle = !current_path_.isEmpty() && saving_path_.isEmpty();
  diff_btn_->setEnabled(idle);
  save_btn_->setEnabled(idle);
  save_btn_->setText(reviewed_sha256_.isEmpty() ? QStringLiteral("Save Card")
                                                : QStringLiteral("Confirm Save"));
  revert_btn_->setEnabled(idle && (dirty_ || !json_parse_errors_.isEmpty()));
}

void CardEditorView::set_status(const QString& text) { status_label_->setText(text); }

void CardEditorView::set_errors(const QStringList& errors) {
  error_list_->clear();
  error_list_->addItems(errors);
  error_list_->setVisible(!errors.isEmpty());
}

void CardEditorView::clear_errors() {
  error_list_->clear();
  error_list_->setVisible(false);
}

QJsonObject CardEditorView::resolve_schema(const QJsonObject& node, int depth) const {
  if (depth > 16) return node;
  QJsonObject merged;

  auto merge_into = [](QJsonObject& dst, const QJsonObject& src) {
    for (auto it = src.begin(); it != src.end(); ++it) {
      const QString key = it.key();
      if (key == QStringLiteral("properties") && it.value().isObject()) {
        QJsonObject props = dst.value(QStringLiteral("properties")).toObject();
        const QJsonObject add = it.value().toObject();
        for (auto p = add.begin(); p != add.end(); ++p) props.insert(p.key(), p.value());
        dst.insert(QStringLiteral("properties"), props);
      } else if (key == QStringLiteral("required") && it.value().isArray()) {
        QJsonArray req = dst.value(QStringLiteral("required")).toArray();
        QSet<QString> seen;
        for (const QJsonValue& v : req) seen.insert(v.toString());
        for (const QJsonValue& v : it.value().toArray()) {
          if (!seen.contains(v.toString())) {
            req.append(v);
            seen.insert(v.toString());
          }
        }
        dst.insert(QStringLiteral("required"), req);
      } else {
        dst.insert(key, it.value());
      }
    }
  };

  if (node.contains(QStringLiteral("$ref"))) {
    const QString ref = node.value(QStringLiteral("$ref")).toString();
    const QString prefix = QStringLiteral("#/$defs/");
    if (ref.startsWith(prefix)) {
      const QString def_name = ref.mid(prefix.size());
      if (defs_.contains(def_name)) {
        merge_into(merged, resolve_schema(defs_.value(def_name).toObject(), depth + 1));
      }
    }
  }

  if (node.contains(QStringLiteral("allOf")) && node.value(QStringLiteral("allOf")).isArray()) {
    for (const QJsonValue& sub_val : node.value(QStringLiteral("allOf")).toArray()) {
      const QJsonObject sub = sub_val.toObject();
      if (sub.contains(QStringLiteral("if"))) continue;  // conditional validation rule
      merge_into(merged, resolve_schema(sub, depth + 1));
    }
  }

  // Copy local sibling keywords (e.g. description alongside $ref or allOf).
  QJsonObject local;
  for (auto it = node.begin(); it != node.end(); ++it) {
    if (it.key() == QStringLiteral("$ref") || it.key() == QStringLiteral("allOf")) continue;
    local.insert(it.key(), it.value());
  }
  merge_into(merged, local);

  // Unwrap nullable oneOf / anyOf (e.g. [{ "$ref": "#/$defs/id" }, { "type": "null" }]).
  const QString union_key =
      merged.contains(QStringLiteral("oneOf"))
          ? QStringLiteral("oneOf")
          : (merged.contains(QStringLiteral("anyOf")) ? QStringLiteral("anyOf") : QString());
  if (!union_key.isEmpty() && merged.value(union_key).isArray()) {
    bool has_null = false;
    QJsonObject non_null;
    int non_null_count = 0;
    for (const QJsonValue& branch_val : merged.value(union_key).toArray()) {
      const QJsonObject branch = resolve_schema(branch_val.toObject(), depth + 1);
      if (branch.value(QStringLiteral("type")).toString() == QStringLiteral("null")) {
        has_null = true;
      } else {
        non_null = branch;
        ++non_null_count;
      }
    }
    if (non_null_count == 1) {
      const QString saved_desc = merged.value(QStringLiteral("description")).toString();
      merged.remove(union_key);
      merge_into(merged, non_null);
      if (!saved_desc.isEmpty()) merged.insert(QStringLiteral("description"), saved_desc);
      if (has_null) merged.insert(QStringLiteral("x-resolved-nullable"), true);
    }
  }

  return merged;
}

QJsonValue CardEditorView::value_at(const QJsonObject& root, const QStringList& path, bool* found) {
  if (found) *found = false;
  if (path.isEmpty()) return QJsonValue();
  QJsonObject obj = root;
  for (int i = 0; i < path.size() - 1; ++i) {
    const QJsonValue next = obj.value(path[i]);
    if (!next.isObject()) return QJsonValue();
    obj = next.toObject();
  }
  if (!obj.contains(path.last())) return QJsonValue();
  if (found) *found = true;
  return obj.value(path.last());
}

void CardEditorView::set_value_at(QJsonObject& root, const QStringList& path,
                                  const QJsonValue& value, bool remove_key) {
  if (path.isEmpty()) return;
  if (path.size() == 1) {
    if (remove_key) {
      root.remove(path.first());
    } else {
      root.insert(path.first(), value);
    }
    return;
  }
  QJsonObject child = root.value(path.first()).toObject();
  set_value_at(child, path.mid(1), value, remove_key);
  root.insert(path.first(), child);
}

void CardEditorView::set_field_value(const QStringList& path, const QJsonValue& value,
                                     bool remove_key) {
  if (loading_form_) return;
  set_value_at(working_front_matter_, path, value, remove_key);
  mark_dirty();
}

void CardEditorView::rebuild_form() {
  loading_form_ = true;
  field_widgets_.clear();
  json_parse_errors_.clear();

  auto* host = new QWidget();
  auto* layout = new QVBoxLayout(host);
  ui::theme_gaps(host, layout, "space_lg", {"space_sm"});

  const QJsonObject resolved_root = resolve_schema(schema_);
  const QJsonObject root_props = resolved_root.value(QStringLiteral("properties")).toObject();
  const QStringList root_required =
      string_list_from_json(resolved_root.value(QStringLiteral("required")).toArray());

  if (root_props.isEmpty()) {
    layout->addWidget(muted_label(
        QStringLiteral("No JSON Schema properties available; showing raw front matter."), host));
    auto* raw_edit = new QPlainTextEdit(host);
    raw_edit->setObjectName(QStringLiteral("card_field__raw"));
    raw_edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    raw_edit->setPlainText(
        QString::fromUtf8(QJsonDocument(working_front_matter_).toJson(QJsonDocument::Indented)));
    layout->addWidget(raw_edit, 1);
    field_widgets_.insert(QStringLiteral("_raw"), raw_edit);
    form_scroll_->setWidget(host);
    form_host_ = host;
    loading_form_ = false;
    return;
  }

  // Partition top-level properties into Identity (scalars / simple arrays) vs nested sections.
  QJsonObject identity_props;
  QJsonObject section_props;
  for (auto it = root_props.begin(); it != root_props.end(); ++it) {
    const QJsonObject prop_schema = resolve_schema(it.value().toObject());
    const QString type = schema_primary_type(prop_schema);
    const bool is_object_section = (type == QStringLiteral("object") &&
                                    prop_schema.contains(QStringLiteral("properties")));
    const bool is_complex_top_array =
        (type == QStringLiteral("array") &&
         schema_primary_type(resolve_schema(prop_schema.value(QStringLiteral("items")).toObject())) ==
             QStringLiteral("object"));
    const bool is_named_section =
        is_object_section || is_complex_top_array || it.key() == QStringLiteral("voice");
    if (is_named_section) {
      section_props.insert(it.key(), prop_schema);
    } else {
      identity_props.insert(it.key(), prop_schema);
    }
  }

  if (!identity_props.isEmpty()) {
    add_section_fields(layout, QStringLiteral("Identity"), identity_props, root_required, {},
                       top_level_identity_order());
  }

  const QStringList section_keys = ordered_keys(section_props, top_level_section_order());
  for (const QString& key : section_keys) {
    const QJsonObject sec_schema = section_props.value(key).toObject();
    const QString type = schema_primary_type(sec_schema);
    if (type == QStringLiteral("object") && sec_schema.contains(QStringLiteral("properties"))) {
      const QJsonObject sub_props = sec_schema.value(QStringLiteral("properties")).toObject();
      const QStringList sub_req =
          string_list_from_json(sec_schema.value(QStringLiteral("required")).toArray());
      add_section_fields(layout, pretty_label(key), sub_props, sub_req, {key}, {});
    } else {
      // Top-level array sections such as Voice, Relations, Forms.
      QJsonObject single;
      single.insert(key, sec_schema);
      add_section_fields(layout, pretty_label(key), single, root_required, {}, {key});
    }
  }

  layout->addStretch(1);
  form_scroll_->setWidget(host);
  form_host_ = host;
  loading_form_ = false;
}

void CardEditorView::add_section_fields(QVBoxLayout* parent_layout, const QString& title,
                                        const QJsonObject& properties,
                                        const QStringList& required_keys,
                                        const QStringList& prefix,
                                        const QStringList& preferred_order) {
  auto* box = new QGroupBox(title, parent_layout->parentWidget());
  auto* form = new QFormLayout(box);
  form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
  ui::theme_grid_gaps(box, form, "space_lg", "space_sm");

  const QSet<QString> req_set(required_keys.cbegin(), required_keys.cend());
  const QStringList keys = ordered_keys(properties, preferred_order);

  for (const QString& key : keys) {
    const QJsonObject field_schema = resolve_schema(properties.value(key).toObject());
    QStringList path = prefix;
    path << key;

    bool found = false;
    const QJsonValue val = value_at(working_front_matter_, path, &found);
    const bool required = req_set.contains(key);

    QWidget* editor = build_field_widget(path, field_schema, required, val, found, box);
    const QString dotted = path.join(QLatin1Char('.'));
    editor->setObjectName(QStringLiteral("card_field_") + dotted);
    const QString accessible = pretty_label(key);
    editor->setAccessibleName(accessible);
    field_widgets_.insert(dotted, editor);

    QString label_text = accessible;
    if (required) label_text += QStringLiteral(" *");
    auto* label = new QLabel(label_text, box);
    label->setBuddy(editor);
    const QString desc = field_schema.value(QStringLiteral("description")).toString();
    if (!desc.isEmpty()) {
      label->setToolTip(desc);
      editor->setToolTip(desc);
    }
    form->addRow(label, editor);
  }

  parent_layout->addWidget(box);
}

QWidget* CardEditorView::build_field_widget(const QStringList& path,
                                            const QJsonObject& field_schema, bool required,
                                            const QJsonValue& current_value, bool present,
                                            QWidget* parent) {
  const QString type = schema_primary_type(field_schema);
  const bool nullable = schema_allows_null(field_schema);
  const QString dotted = path.join(QLatin1Char('.'));

  // 1. Constant field (e.g. version).
  if (type == QStringLiteral("const")) {
    auto* edit = new QLineEdit(parent);
    edit->setReadOnly(true);
    edit->setText(present ? json_value_label(current_value)
                          : json_value_label(field_schema.value(QStringLiteral("const"))));
    return edit;
  }

  // 2. Enum field (string, integer, or nullable).
  if (type == QStringLiteral("enum")) {
    auto* combo = new PickerBox(parent);
    const QJsonArray values = field_schema.value(QStringLiteral("enum")).toArray();
    auto options = std::make_shared<std::vector<QJsonValue>>();
    bool has_null_opt = false;
    for (const QJsonValue& v : values) {
      if (v.isNull()) has_null_opt = true;
    }
    if (!has_null_opt && (!required || !present)) {
      combo->addItem(QStringLiteral("(unset)"));
      options->push_back(QJsonValue(QJsonValue::Undefined));
    }
    for (const QJsonValue& v : values) {
      combo->addItem(json_value_label(v));
      options->push_back(v);
    }
    int matched = -1;
    if (present) {
      for (size_t i = 0; i < options->size(); ++i) {
        if (!(*options)[i].isUndefined() && json_values_equal((*options)[i], current_value)) {
          matched = static_cast<int>(i);
          break;
        }
      }
      if (matched < 0) {
        // Preserve unexpected/invalid value from disk so it isn't silently dropped.
        combo->addItem(json_value_label(current_value));
        options->push_back(current_value);
        matched = static_cast<int>(options->size() - 1);
      }
    } else {
      for (size_t i = 0; i < options->size(); ++i) {
        if ((*options)[i].isUndefined() || (*options)[i].isNull()) {
          matched = static_cast<int>(i);
          break;
        }
      }
    }
    if (matched >= 0) combo->setCurrentIndex(matched);

    connect(combo, &QComboBox::currentIndexChanged, this, [this, path, options](int idx) {
      if (idx < 0 || static_cast<size_t>(idx) >= options->size()) return;
      const QJsonValue chosen = (*options)[static_cast<size_t>(idx)];
      if (chosen.isUndefined()) {
        set_field_value(path, QJsonValue(), /*remove_key=*/true);
      } else {
        set_field_value(path, chosen, /*remove_key=*/false);
      }
    });
    return combo;
  }

  // 3. Boolean field.
  if (type == QStringLiteral("boolean")) {
    auto* check = new QCheckBox(parent);
    if (nullable) check->setTristate(true);
    if (!present || current_value.isNull()) {
      check->setCheckState(nullable ? Qt::PartiallyChecked : Qt::Unchecked);
    } else {
      check->setCheckState(current_value.toBool() ? Qt::Checked : Qt::Unchecked);
    }
    connect(check, &QCheckBox::checkStateChanged, this, [this, path, nullable](Qt::CheckState st) {
      if (st == Qt::PartiallyChecked && nullable) {
        set_field_value(path, QJsonValue::Null);
      } else {
        set_field_value(path, QJsonValue(st == Qt::Checked));
      }
    });
    return check;
  }

  // 4. Integer field (with optional nullable toggle).
  if (type == QStringLiteral("integer")) {
    const int min_v = field_schema.contains(QStringLiteral("minimum"))
                          ? field_schema.value(QStringLiteral("minimum")).toInt()
                          : 0;
    const int max_v = field_schema.contains(QStringLiteral("maximum"))
                          ? field_schema.value(QStringLiteral("maximum")).toInt()
                          : 1000000;
    auto* spin = new NoWheelSpinBox(parent);
    spin->setRange(min_v, max_v);
    const bool has_num = present && current_value.isDouble();
    spin->setValue(has_num ? current_value.toInt() : min_v);

    if (!nullable) {
      connect(spin, &QSpinBox::valueChanged, this,
              [this, path](int v) { set_field_value(path, QJsonValue(v)); });
      return spin;
    }

    auto* wrap = new QWidget(parent);
    auto* row = new QHBoxLayout(wrap);
    ui::theme_gaps(wrap, row, "space_sm", {"0"});
    auto* toggle = new QCheckBox(QStringLiteral("Set"), wrap);
    toggle->setAccessibleName(QStringLiteral("Set ") + pretty_label(path.last()));
    spin->setAccessibleName(pretty_label(path.last()));
    toggle->setChecked(has_num);
    spin->setEnabled(has_num);
    row->addWidget(toggle);
    row->addWidget(spin, 1);

    connect(toggle, &QCheckBox::toggled, this, [this, path, spin, required](bool on) {
      spin->setEnabled(on);
      if (on) {
        set_field_value(path, QJsonValue(spin->value()));
      } else {
        set_field_value(path, QJsonValue::Null, /*remove_key=*/!required);
      }
    });
    connect(spin, &QSpinBox::valueChanged, this, [this, path, toggle](int v) {
      if (toggle->isChecked()) set_field_value(path, QJsonValue(v));
    });
    return wrap;
  }

  // 5. Floating-point number field (with optional nullable toggle).
  if (type == QStringLiteral("number")) {
    const double min_v = field_schema.contains(QStringLiteral("minimum"))
                             ? field_schema.value(QStringLiteral("minimum")).toDouble()
                             : -1000000.0;
    const double max_v = field_schema.contains(QStringLiteral("maximum"))
                             ? field_schema.value(QStringLiteral("maximum")).toDouble()
                             : 1000000.0;
    auto* spin = new NoWheelDoubleSpinBox(parent);
    spin->setDecimals(2);
    spin->setSingleStep(0.1);
    spin->setRange(min_v, max_v);
    const bool has_num = present && current_value.isDouble();
    spin->setValue(has_num ? current_value.toDouble() : min_v);

    if (!nullable) {
      connect(spin, &QDoubleSpinBox::valueChanged, this,
              [this, path](double v) { set_field_value(path, QJsonValue(v)); });
      return spin;
    }

    auto* wrap = new QWidget(parent);
    auto* row = new QHBoxLayout(wrap);
    ui::theme_gaps(wrap, row, "space_sm", {"0"});
    auto* toggle = new QCheckBox(QStringLiteral("Set"), wrap);
    toggle->setAccessibleName(QStringLiteral("Set ") + pretty_label(path.last()));
    spin->setAccessibleName(pretty_label(path.last()));
    toggle->setChecked(has_num);
    spin->setEnabled(has_num);
    row->addWidget(toggle);
    row->addWidget(spin, 1);

    connect(toggle, &QCheckBox::toggled, this, [this, path, spin, required](bool on) {
      spin->setEnabled(on);
      if (on) {
        set_field_value(path, QJsonValue(spin->value()));
      } else {
        set_field_value(path, QJsonValue::Null, /*remove_key=*/!required);
      }
    });
    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, path, toggle](double v) {
      if (toggle->isChecked()) set_field_value(path, QJsonValue(v));
    });
    return wrap;
  }

  // 6. Array fields.
  if (type == QStringLiteral("array")) {
    const QJsonObject item_schema =
        resolve_schema(field_schema.value(QStringLiteral("items")).toObject());
    const QString item_type = schema_primary_type(item_schema);
    const bool min_items_required = field_schema.value(QStringLiteral("minItems")).toInt(0) > 0;

    // 6a. Array of strings / tags / enums.
    if (item_type == QStringLiteral("string") || item_type == QStringLiteral("enum")) {
      QStringList items;
      if (present && current_value.isArray()) {
        for (const QJsonValue& v : current_value.toArray()) {
          if (v.isString()) items << v.toString();
        }
      }
      if (is_tag_like_string_array(item_schema)) {
        auto* edit = new QLineEdit(parent);
        edit->setPlaceholderText(QStringLiteral("comma-separated tags"));
        edit->setText(items.join(QStringLiteral(", ")));
        connect(edit, &QLineEdit::textChanged, this,
                [this, path, nullable, required, min_items_required](const QString& text) {
                  QJsonArray arr;
                  for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                    const QString trimmed = part.trimmed();
                    if (!trimmed.isEmpty()) arr.append(trimmed);
                  }
                  if (arr.isEmpty() && nullable) {
                    set_field_value(path, QJsonValue::Null);
                  } else if (arr.isEmpty() && !required && min_items_required) {
                    set_field_value(path, QJsonValue(), /*remove_key=*/true);
                  } else {
                    set_field_value(path, arr);
                  }
                });
        return edit;
      }

      auto* edit = new QPlainTextEdit(parent);
      edit->setPlaceholderText(QStringLiteral("One item per line"));
      edit->setMaximumHeight(78);
      edit->setPlainText(items.join(QLatin1Char('\n')));
      connect(edit, &QPlainTextEdit::textChanged, this,
              [this, edit, path, nullable, required, min_items_required]() {
                QJsonArray arr;
                for (const QString& line : edit->toPlainText().split(QLatin1Char('\n'))) {
                  const QString trimmed = line.trimmed();
                  if (!trimmed.isEmpty()) arr.append(trimmed);
                }
                if (arr.isEmpty() && nullable) {
                  set_field_value(path, QJsonValue::Null);
                } else if (arr.isEmpty() && !required && min_items_required) {
                  set_field_value(path, QJsonValue(), /*remove_key=*/true);
                } else {
                  set_field_value(path, arr);
                }
              });
      return edit;
    }

    // 6b. Complex arrays of objects (forms, relations, romance.pairs, art.locks, meters, etc.).
    auto* edit = new QPlainTextEdit(parent);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    edit->setMaximumHeight(110);
    edit->setPlaceholderText(QStringLiteral("JSON array (leave empty if unused)"));
    if (present && current_value.isArray()) {
      edit->setPlainText(QString::fromUtf8(
          QJsonDocument(current_value.toArray()).toJson(QJsonDocument::Indented)));
    }
    connect(edit, &QPlainTextEdit::textChanged, this,
            [this, edit, path, dotted, nullable, required]() {
              if (loading_form_) return;
              const QString raw = edit->toPlainText().trimmed();
              if (raw.isEmpty()) {
                json_parse_errors_.remove(dotted);
                if (nullable) {
                  set_field_value(path, QJsonValue::Null);
                } else if (!required) {
                  set_field_value(path, QJsonValue(), /*remove_key=*/true);
                } else {
                  set_field_value(path, QJsonArray());
                }
                return;
              }
              QJsonParseError err{};
              const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
              if (err.error != QJsonParseError::NoError || !doc.isArray()) {
                json_parse_errors_.insert(
                    dotted, err.error != QJsonParseError::NoError
                                ? err.errorString()
                                : QStringLiteral("expected a JSON array"));
                mark_dirty();
                return;
              }
              json_parse_errors_.remove(dotted);
              set_field_value(path, doc.array());
            });
    return edit;
  }

  // 7. Nested / nullable object field inside a section (e.g. abilities.signature_skill).
  if (type == QStringLiteral("object")) {
    auto* edit = new QPlainTextEdit(parent);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    edit->setMaximumHeight(96);
    edit->setPlaceholderText(QStringLiteral("JSON object (leave empty for null)"));
    if (present && current_value.isObject()) {
      edit->setPlainText(QString::fromUtf8(
          QJsonDocument(current_value.toObject()).toJson(QJsonDocument::Indented)));
    }
    connect(edit, &QPlainTextEdit::textChanged, this,
            [this, edit, path, dotted, nullable, required]() {
              if (loading_form_) return;
              const QString raw = edit->toPlainText().trimmed();
              if (raw.isEmpty()) {
                json_parse_errors_.remove(dotted);
                if (nullable) {
                  set_field_value(path, QJsonValue::Null);
                } else if (!required) {
                  set_field_value(path, QJsonValue(), /*remove_key=*/true);
                } else {
                  set_field_value(path, QJsonObject());
                }
                return;
              }
              QJsonParseError err{};
              const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
              if (err.error != QJsonParseError::NoError || !doc.isObject()) {
                json_parse_errors_.insert(
                    dotted, err.error != QJsonParseError::NoError
                                ? err.errorString()
                                : QStringLiteral("expected a JSON object"));
                mark_dirty();
                return;
              }
              json_parse_errors_.remove(dotted);
              set_field_value(path, doc.object());
            });
    return edit;
  }

  // 8. String / nullable string field.
  const QString initial = (present && current_value.isString()) ? current_value.toString() : QString();
  if (is_multiline_string_field(path)) {
    auto* edit = new QPlainTextEdit(parent);
    edit->setMaximumHeight(64);
    if (nullable) edit->setPlaceholderText(QStringLiteral("(TBD / null)"));
    edit->setPlainText(initial);
    connect(edit, &QPlainTextEdit::textChanged, this, [this, edit, path, nullable]() {
      const QString text = edit->toPlainText();
      if (nullable && text.trimmed().isEmpty()) {
        set_field_value(path, QJsonValue::Null);
      } else {
        set_field_value(path, QJsonValue(text));
      }
    });
    return edit;
  }

  auto* edit = new QLineEdit(parent);
  if (nullable) edit->setPlaceholderText(QStringLiteral("(TBD / null)"));
  edit->setText(initial);
  connect(edit, &QLineEdit::textChanged, this, [this, path, nullable](const QString& text) {
    if (nullable && text.trimmed().isEmpty()) {
      set_field_value(path, QJsonValue::Null);
    } else {
      set_field_value(path, QJsonValue(text));
    }
  });
  return edit;
}

}  // namespace rp::dashboard::cast
