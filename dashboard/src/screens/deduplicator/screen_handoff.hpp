#pragma once

#include "core/selection_manifest.hpp"
#include "model.hpp"

#include <QDir>
#include <QFileInfo>
#include <QString>

#include <set>
#include <string>

namespace rp::dashboard::deduplicator {

inline std::string build_keepers_manifest_json_from_review(const Review& review,
                                                           std::string* error = nullptr) {
  std::set<std::string> seen;
  QList<selection::Member> members;
  int idx = 0;
  for (const auto& pair : review.pairs()) {
    const std::string& p = pair.keep.path;
    if (p.empty() || !seen.insert(p).second) continue;
    const QFileInfo fi(QString::fromStdString(p));
    if (!fi.isFile()) continue;
    try {
      const QString mid = QStringLiteral("keeper-%1").arg(++idx);
      const QByteArray sha = selection::digest(fi.dir(), fi.fileName(), mid);
      members.append(selection::Member{
          mid, fi.absoluteFilePath(), sha, QStringLiteral("deduplicator"),
          QStringLiteral("keepers"), fi.fileName(), std::nullopt, std::nullopt, false,
          selection::Roles{true, true, true, false}, std::nullopt, {}});
    } catch (const std::exception&) {
      continue;
    }
  }
  if (members.isEmpty()) {
    if (error) *error = "No readable keeper image files found for handoff.";
    return {};
  }
  try {
    selection::Selection sel(std::move(members), {}, QStringLiteral("dedup-keepers"));
    return sel.to_json_bytes().toStdString();
  } catch (const std::exception& ex) {
    if (error) *error = ex.what();
    return {};
  }
}

}  // namespace rp::dashboard::deduplicator
