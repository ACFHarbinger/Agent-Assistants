#pragma once

#include <QBuffer>
#include <QComboBox>
#include <QHeaderView>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>

#include "net/api_client.hpp"

namespace rp::dashboard::private_catalog {

// Characters listings only. The server's CHARACTER_STATUS_MACHINE (listing_history.py in the
// host's catalog) decides which change is allowed; game characters keep Active/Concept/Archived.
inline QStringList characterStatuses() {
  return {"Concept", "Reference", "Archived", "Dropped"};
}

inline QStringList characterRoles() {
  return {"staff", "boss", "elite", "playable", "mob", "event", "other"};
}

inline QStringList sourceTypes() {
  return {"Anime", "Hentai", "Manga", "Game", "Doujinshi", "Other"};
}

inline QPushButton* button(const QString& caption, const char* name, QWidget* parent) {
  auto* out = new QPushButton(caption, parent);
  out->setObjectName(name);
  return out;
}

inline QLabel* plain_label(QWidget* parent) {
  auto* out = new QLabel(parent);
  out->setTextFormat(Qt::PlainText);
  out->setWordWrap(true);
  return out;
}

inline QLineEdit* edit(const char* name, QWidget* parent) {
  auto* out = new QLineEdit(parent);
  out->setObjectName(name);
  out->setDragEnabled(false);
  return out;
}

inline QTableWidget* table(const QStringList& headers, const char* name, QWidget* parent) {
  auto* out = new QTableWidget(0, headers.size(), parent);
  out->setObjectName(name);
  out->setHorizontalHeaderLabels(headers);
  out->setEditTriggers(QAbstractItemView::NoEditTriggers);
  out->setSelectionBehavior(QAbstractItemView::SelectRows);
  out->setAlternatingRowColors(true);
  out->setShowGrid(false);
  out->verticalHeader()->hide();
  out->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  out->horizontalHeader()->setStretchLastSection(true);
  return out;
}

inline void add_row(QTableWidget* out, const QStringList& cells) {
  const int row = out->rowCount();
  out->insertRow(row);
  for (int col = 0; col < cells.size(); ++col)
    out->setItem(row, col, new QTableWidgetItem(cells.at(col)));
}

// Repopulation may emit selection changes; callers explicitly reload once.
inline void choices(QComboBox* out, const QJsonArray& rows, const QString& id, const QString& omit = {}) {
  const QSignalBlocker block(out);
  const auto held = out->currentData();
  out->clear();
  for (const auto& value : rows) {
    const auto row = value.toObject();
    const auto key = row.value(id).toString();
    if (!key.isEmpty() && key != omit) out->addItem(row.value("label").toString(key), key);
  }
  const int previous = out->findData(held);
  if (previous >= 0) out->setCurrentIndex(previous);
}

inline QJsonArray tag_list(const QLineEdit* field) {
  QJsonArray result;
  for (const auto& tag : field->text().split(',')) {
    if (!tag.trimmed().isEmpty()) result.append(tag.trimmed());
  }
  return result;
}

inline QStringList tag_names(const QJsonArray& tags) {
  QStringList names;
  for (const auto& tag : tags) names.append(tag.toString());
  return names;
}

inline QImage preview_image(const QByteArray& bytes, const QSize& bounds) {
  // Match the catalog's verified byte limit. Bound the source as well, since
  // some readers allocate the full image before scaling it down.
  constexpr qsizetype kMaxBytes = 24 * 1024 * 1024;
  constexpr qint64 kMaxPixels = 64 * 1024 * 1024;
  if (bytes.isEmpty() || bytes.size() > kMaxBytes || bounds.isEmpty()) return {};

  QBuffer buffer;
  buffer.setData(bytes);
  if (!buffer.open(QIODevice::ReadOnly)) return {};
  QImageReader reader(&buffer);
  const auto format = reader.format().toLower();
  if (format != "png" && format != "jpeg") return {};
  const auto source = reader.size();
  if (source.isEmpty() || source.width() > 16384 || source.height() > 16384 ||
      qint64(source.width()) * source.height() > kMaxPixels) return {};

  reader.setAutoTransform(true);
  const bool rotated = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
  const auto scaled = source.scaled(rotated ? bounds.transposed() : bounds, Qt::KeepAspectRatio);
  reader.setScaledSize(scaled.expandedTo(QSize(1, 1)));
  return reader.read();
}

inline void show_preview(QLabel* target, const ApiResponse& response, const QSize& size) {
  const auto image = response.ok ? preview_image(response.raw_body, size) : QImage{};
  if (image.isNull()) {
    target->setText(QWidget::tr("Preview unavailable"));
  } else {
    target->setPixmap(QPixmap::fromImage(image));
  }
}

}  // namespace rp::dashboard::private_catalog
