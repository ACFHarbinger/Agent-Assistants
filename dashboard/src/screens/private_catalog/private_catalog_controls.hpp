#pragma once

#include <QComboBox>
#include <QHeaderView>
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

inline void show_preview(QLabel* target, const ApiResponse& response, const QSize& size) {
  QPixmap image;
  if (response.ok && response.raw_body.size() <= 1024 * 1024 &&
      image.loadFromData(response.raw_body, "PNG")) {
    target->setPixmap(image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  } else {
    target->setText(QWidget::tr("Preview unavailable"));
  }
}

}  // namespace rp::dashboard::private_catalog
