#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>

#include <optional>

class QComboBox;
class QFormLayout;
class QLineEdit;
class QPlainTextEdit;
class QWidget;

namespace rp::dashboard::private_catalog {

// A character's role and the types of its entity links. Holds only the user's edits against the
// values last read from the catalog, so a save sends nothing that was not changed here.
class LibraryRelations : public QObject {
 public:
  LibraryRelations(QWidget* page, QObject* parent);
  void addRoleRow(QFormLayout* form);
  void addLinkRows(QFormLayout* form);
  // Show an entry, forgetting every edit.
  void load(const QJsonObject& entry, const QJsonArray& listings);
  // Take newer catalog state for the open entry. Edited fields keep their draft.
  void refresh(const QJsonObject& entry, const QJsonArray& listings);
  // The entities currently linked in the editor. A peer that leaves loses its draft type.
  void setPeers(const QJsonArray& peers);
  bool dirty() const { return role_draft_.has_value() || !drafts_.isEmpty(); }
  void addTo(QJsonObject& row, bool linksChanged) const;

 private:
  struct Draft {
    QJsonObject value, from;
  };
  QJsonObject stored(const QString& peer) const;
  QString nameOf(const QString& id) const;
  void rebuild(const QList<QPair<QString, QString>>& peers);

  QWidget* page_;
  QComboBox* role_;
  QWidget* links_;
  QFormLayout* link_rows_;
  QLineEdit* reason_;
  QPlainTextEdit* history_;
  QJsonArray listings_;
  QJsonObject saved_;  // peer id -> {relation, direction}
  QJsonArray saved_peers_;
  QMap<QString, Draft> drafts_;
  QList<QPair<QString, QString>> rows_;  // peer id and name, in display order
  QString saved_role_;
  std::optional<QString> role_draft_;
  // A catalog service from before link types rejects the new save keys.
  bool supported_ = true;
};

}  // namespace rp::dashboard::private_catalog
