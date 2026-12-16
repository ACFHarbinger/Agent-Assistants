#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

namespace rp::dashboard::private_catalog {

class LibraryAssociations {
 public:
  explicit LibraryAssociations(const QJsonArray& listings) {
    for (const auto& value : listings) {
      const auto row = value.toObject();
      if (row["kind"] != "character") continue;
      const auto id = row["id"].toString();
      if (id.isEmpty()) continue;
      addIds(characterRefs_[id], row["refs"].toArray());
      const auto relations = row["entity_relations"].toObject();
      for (auto it = relations.begin(); it != relations.end(); ++it) {
        const auto link = it.value().toObject();
        if (link["relation"] != "based_on") continue;
        const bool out = link["direction"] == "out";
        derived_[out ? it.key() : id].insert(out ? id : it.key());
        basedOn_[out ? id : it.key()].insert(out ? it.key() : id);
      }
    }
  }

  // With basedOn, images also pass one hop along "based on" links: to a character from either
  // end of its links, and to a source from the characters based on its linked ones.
  QSet<QString> refIds(const QString& kind, const QJsonArray& directRefs, const QJsonArray& links,
                       const QString& id = {}, bool basedOn = false) const {
    QSet<QString> ids;
    addIds(ids, directRefs);
    if (kind == "source") {
      for (const auto& link : links) ids.unite(characterRefs_.value(link.toString()));
    }
    if (basedOn) {
      for (const auto& peer : basedOnPeers(kind, links, id)) ids.unite(characterRefs_.value(peer));
    }
    return ids;
  }

  // The images that are present only because of "based on" links, with the characters they come from.
  QHash<QString, QStringList> via(const QString& kind, const QJsonArray& directRefs,
                                  const QJsonArray& links, const QString& id) const {
    const auto without = refIds(kind, directRefs, links);
    QHash<QString, QStringList> result;
    auto peers = basedOnPeers(kind, links, id).values();
    peers.sort();
    for (const auto& peer : peers) {
      for (const auto& ref : characterRefs_.value(peer) - without) result[ref].append(peer);
    }
    return result;
  }

 private:
  QSet<QString> basedOnPeers(const QString& kind, const QJsonArray& links, const QString& id) const {
    if (kind != "source") return basedOn_.value(id) | derived_.value(id);
    QSet<QString> peers;
    for (const auto& link : links) peers.unite(derived_.value(link.toString()));
    return peers;
  }

  static void addIds(QSet<QString>& ids, const QJsonArray& refs) {
    for (const auto& ref : refs) {
      const auto id = ref.toString();
      if (!id.isEmpty()) ids.insert(id);
    }
  }

  QHash<QString, QSet<QString>> characterRefs_;
  // basedOn_[x]: the characters x is based on. derived_[x]: the characters based on x.
  QHash<QString, QSet<QString>> basedOn_, derived_;
};

}  // namespace rp::dashboard::private_catalog
