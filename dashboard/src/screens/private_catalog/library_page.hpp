#pragma once

#include "private_catalog_workspace.hpp"

#include <QCache>
#include <QPixmap>
#include <QPointer>
#include <QQueue>
#include <QStackedWidget>

namespace rp::dashboard::private_catalog {

class LibraryEditor;
class LibraryGrid;

class LibraryPage final : public QStackedWidget {
 public:
  LibraryPage(CatalogWorkspace::Fetch fetch, QWidget* records, QWidget* parent);
  void populate(const QJsonArray& listings, const QJsonArray& references);
  void showRecords();
  void saved(const QString& id, const QString& deleted);
  std::function<void(const QJsonObject&)> write;

 private:
  struct Tab {
    QString kind, current;
    LibraryGrid* grid;
    LibraryEditor* editor;
    bool creating = false;
  };
  struct Request {
    QPointer<QLabel> target;
    QString id;
  };
  void choose(Tab& tab, const QString& id);
  void select(Tab& tab, const QJsonObject& row);
  void gallery(const QString& id);
  void preview(const QString& id);
  void thumbnail(QLabel* target, const QString& id);
  void next();
  CatalogWorkspace::Fetch fetch_;
  QTabWidget* tabs_;
  LibraryGrid* images_;
  QWidget* records_;
  QList<Tab> sections_;
  QJsonArray references_, listings_;
  QQueue<Request> pending_;
  QCache<QString, QPixmap> cache_{96};
  int savedTab_ = -1;
  bool busy_ = false;
};
}  // namespace rp::dashboard::private_catalog
