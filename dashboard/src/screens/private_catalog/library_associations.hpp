#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>

namespace rp::dashboard::private_catalog {

class LibraryAssociations {
 public:
  explicit LibraryAssociations(const QJsonArray& listings) {
    for (const auto& value : listings) {
      const auto row = value.toObject();
      if (row["kind"] != "character") continue;
      const auto id = row["id"].toString();
      if (!id.isEmpty()) addIds(characterRefs_[id], row["refs"].toArray());
    }
  }

  QSet<QString> refIds(const QString& kind, const QJsonArray& directRefs, const QJsonArray& links) const {
    QSet<QString> ids;
    addIds(ids, directRefs);
    if (kind == "source") {
      for (const auto& link : links) ids.unite(characterRefs_.value(link.toString()));
    }
    return ids;
  }

 private:
  static void addIds(QSet<QString>& ids, const QJsonArray& refs) {
    for (const auto& ref : refs) {
      const auto id = ref.toString();
      if (!id.isEmpty()) ids.insert(id);
    }
  }

  QHash<QString, QSet<QString>> characterRefs_;
};

}  // namespace rp::dashboard::private_catalog
