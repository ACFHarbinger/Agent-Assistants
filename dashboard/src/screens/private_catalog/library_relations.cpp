#include "library_relations.hpp"

#include "private_catalog_controls.hpp"

#include <QFormLayout>
#include <QPlainTextEdit>
#include <QWheelEvent>
#include <QWidget>

namespace rp::dashboard::private_catalog {
namespace {

// These combos sit in a scrolling form and write history when saved, so the wheel scrolls the
// form and never picks a value.
class ChoiceBox : public QComboBox {
 public:
  explicit ChoiceBox(QWidget* parent) : QComboBox(parent) { setFocusPolicy(Qt::StrongFocus); }

 protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

QJsonObject relation(const QString& type, const QString& direction = {}) {
  return {{"relation", type}, {"direction", direction}};
}

QList<QJsonObject> relationChoices() {
  return {relation("related"), relation("based_on", "out"), relation("based_on", "in"),
          relation("alt_outfit_of", "out"), relation("alt_outfit_of", "in")};
}

QString describe(const QJsonValue& value, const QString& peer) {
  if (!value.isObject()) return QObject::tr("Not linked");
  const auto type = value.toObject().value("relation").toString();
  const bool out = value.toObject().value("direction") == "out";
  if (type == "based_on")
    return (out ? QObject::tr("Based on %1") : QObject::tr("%1 is based on this")).arg(peer);
  if (type == "alt_outfit_of")
    return (out ? QObject::tr("Alt outfit of %1") : QObject::tr("%1 is an alt outfit of this")).arg(peer);
  return QObject::tr("Related");
}

}  // namespace

LibraryRelations::LibraryRelations(QWidget* page, QObject* parent) : QObject(parent), page_(page) {
  role_ = new ChoiceBox(page);
  role_->setObjectName("libraryRole");
  role_->addItem(tr("Not set"), QString(""));
  for (auto role : characterRoles()) {
    const auto value = role;
    role[0] = role.at(0).toUpper();
    role_->addItem(role, value);
  }
  connect(role_, &QComboBox::currentIndexChanged, this, [this] {
    const auto value = role_->currentData().toString();
    if (value == saved_role_) role_draft_.reset();
    else role_draft_ = value;
  });
  links_ = new QWidget(page);
  link_rows_ = new QFormLayout(links_);
  link_rows_->setContentsMargins(0, 0, 0, 0);
  link_rows_->setRowWrapPolicy(QFormLayout::WrapLongRows);
  reason_ = edit("libraryRelationReason", page);
  reason_->setPlaceholderText(tr("Why did these links change? Optional"));
  history_ = new QPlainTextEdit(page);
  history_->setObjectName("libraryRelationHistory");
  history_->setReadOnly(true);
  history_->setMaximumHeight(100);
  history_->setPlaceholderText(tr("No recorded link changes"));
}

void LibraryRelations::addRoleRow(QFormLayout* form) { form->addRow(tr("Role"), role_); }

void LibraryRelations::addLinkRows(QFormLayout* form) {
  form->addRow(tr("Link types"), links_);
  form->addRow(tr("Link change reason"), reason_);
  form->addRow(tr("Link history"), history_);
}

void LibraryRelations::load(const QJsonObject& entry, const QJsonArray& listings) {
  drafts_.clear();
  role_draft_.reset();
  reason_->clear();
  refresh(entry, listings);
}

void LibraryRelations::refresh(const QJsonObject& entry, const QJsonArray& listings) {
  listings_ = listings;
  saved_ = entry.value("entity_relations").toObject();
  saved_peers_ = entry.value("entity_links").toArray();
  bool characters = false, typed = false;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["kind"] != "character") continue;
    characters = true;
    typed = typed || row.contains("role") || row.contains("entity_relations");
  }
  supported_ = typed || !characters;
  const auto hint = supported_ ? QString{} : tr("This catalog service does not support roles or link types yet.");
  for (QWidget* control : QList<QWidget*>{role_, links_, reason_}) {
    control->setEnabled(supported_);
    control->setToolTip(hint);
  }

  saved_role_ = entry.value("role").toString();
  if (role_draft_ == saved_role_) role_draft_.reset();
  if (!role_draft_) {
    const QSignalBlocker block(role_);
    if (role_->findData(saved_role_) < 0) role_->addItem(saved_role_, saved_role_);
    role_->setCurrentIndex(role_->findData(saved_role_));
  }
  drafts_.removeIf([this](QMap<QString, Draft>::iterator it) { return it->value == stored(it.key()); });

  QStringList events;
  for (const auto& value : entry.value("relation_history").toArray()) {
    const auto event = value.toObject();
    const auto peer = nameOf(event["peer"].toString());
    auto line = QString("%1 · %2 · %3 · %4 → %5")
                    .arg(event["changed_at"].toString(), event["actor"].toString(), peer,
                         describe(event["previous"], peer), describe(event["current"], peer));
    if (!event["reason"].toString().isEmpty()) line += "  " + event["reason"].toString();
    events.prepend(line);
  }
  history_->setPlainText(events.join('\n'));
}

QJsonObject LibraryRelations::stored(const QString& peer) const {
  return saved_.contains(peer) ? saved_.value(peer).toObject() : relation("related");
}

QString LibraryRelations::nameOf(const QString& id) const {
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["id"] == id) return row["name"].toString(id);
  }
  return id;
}

void LibraryRelations::setPeers(const QJsonArray& peers) {
  drafts_.removeIf([&peers](QMap<QString, Draft>::iterator it) { return !peers.contains(it.key()); });
  QList<QPair<QString, QString>> shown;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["kind"] == "character" && peers.contains(row["id"]))
      shown.append({row["id"].toString(), row["name"].toString()});
  }
  // Keep the combos while the same peers are shown, so a refresh does not take one from under the user.
  if (shown != rows_) rebuild(shown);
  for (auto* box : links_->findChildren<QComboBox*>()) {
    const auto peer = box->property("peer").toString();
    const auto value = drafts_.contains(peer) ? drafts_.value(peer).value : stored(peer);
    const QSignalBlocker block(box);
    box->setCurrentIndex(qMax(0, int(relationChoices().indexOf(value))));
  }
}

void LibraryRelations::rebuild(const QList<QPair<QString, QString>>& peers) {
  while (link_rows_->rowCount()) link_rows_->removeRow(0);
  rows_ = peers;
  for (const auto& [id, name] : rows_) {
    auto* label = plain_label(links_);
    label->setText(name);
    auto* box = new ChoiceBox(links_);
    box->setObjectName("libraryRelationType");
    box->setProperty("peer", id);
    box->setAccessibleName(tr("Link to %1").arg(name));
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(16);
    for (const auto& choice : relationChoices()) box->addItem(describe(choice, name));
    link_rows_->addRow(label, box);
    connect(box, &QComboBox::currentIndexChanged, this, [this, id = id](int index) {
      const auto value = relationChoices().value(index);
      if (value == stored(id)) {
        drafts_.remove(id);
      } else if (drafts_.contains(id)) {
        drafts_[id].value = value;
      } else {
        // `from` stays what the edit started from, so a newer remote type is not overwritten.
        // A link that is not saved yet has no stored type to name.
        drafts_.insert(id, {value, saved_peers_.contains(id) ? stored(id) : QJsonObject{}});
      }
    });
  }
}

void LibraryRelations::addTo(QJsonObject& row, bool linksChanged) const {
  if (!supported_) return;
  if (role_draft_) row.insert("role", *role_draft_);
  QJsonObject relations;
  for (auto it = drafts_.cbegin(); it != drafts_.cend(); ++it) {
    auto value = it->value;
    if (!it->from.isEmpty()) value.insert("from", it->from);
    relations.insert(it.key(), value);
  }
  if (!relations.isEmpty()) row.insert("entity_relations", relations);
  if (relations.isEmpty() && !linksChanged) return;
  QJsonObject change{{"reason", reason_->text().trimmed()}};
  const auto actor = page_->window()->property("catalogOperator").toString();
  if (!actor.isEmpty()) change.insert("actor", actor);
  row.insert("relation_change", change);
}

}  // namespace rp::dashboard::private_catalog
