#pragma once

#include "private_catalog_workspace.hpp"
#include "ui/frame/background_job.hpp"

#include <QCache>
#include <QPixmap>
#include <QPointer>
#include <QQueue>
#include <QStackedWidget>

class QMenu;

namespace rp::dashboard::private_catalog {

class LibraryEditor;
class LibraryGrid;
class LibraryTags;
class GameLibrary;

class LibraryPage final : public QStackedWidget {
 public:
  LibraryPage(CatalogWorkspace::Fetch fetch, QWidget* records, bool personal, QWidget* parent);
  void populate(const QJsonArray& listings, const QJsonArray& references, QJsonObject categories);
  void showRecords();
  std::function<void(QString, QWidget*)> deleteReference;
  std::function<void(QString, QString)> unlinkReference;
  void populateGames(const QJsonObject& data, const QString& saved = {});
  void saved(const QString& id, const QString& deleted, const QString& resetKind);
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
  void confirmReset(int index, int count, bool personal);
  void choose(Tab& tab, const QString& id);
  void select(Tab& tab, const QJsonObject& row);
  QJsonArray rowsFor(const QString& kind) const;
  void gallery(const QString& id);
  void gameGallery(const QString& id);
  QString labelFor(const QString& id) const;
  void view(const QStringList& ids, int index, QWidget* parent);
  void imageActions(QMenu* menu, const QString& listing, const QString& ref,
                    LibraryEditor* draft = nullptr);
  void showAll(int index, const QStringList& ids);
  void refreshAll(const QStringList& ids);
  QPointer<LibraryGrid> allGrid_;
  int allIndex_ = -1;
  QStringList allIds_;
  QString galleryListing_, galleryGame_;
  QStringList galleryIds_;
  void thumbnail(QLabel* target, const QString& id);
  void next();
  CatalogWorkspace::Fetch fetch_;
  QTabWidget* tabs_;
  LibraryTags* tags_;
  GameLibrary* games_;
  LibraryGrid* images_;
  QWidget* records_;
  QList<Tab> sections_;
  QJsonArray references_, listings_;
  QQueue<Request> pending_;
  QCache<QString, QPixmap> cache_{96};
  int savedTab_ = -1;
  bool busy_ = false;
  common::BackgroundJob preview_job_;
  bool basedOn_ = false;
};
}  // namespace rp::dashboard::private_catalog
