#pragma once
#include "private_catalog_workspace.hpp"

#include <QComboBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTreeWidget>

class QHBoxLayout;
class QVBoxLayout;
namespace rp::dashboard::private_catalog {
class LibraryGrid;

// The image key a game character's card and portrait show. Its own cover when it has one;
// otherwise, for display only and never saved: its canonical locked concept, else its latest
// concept (newest created date, then highest version; rejected ones skipped), else its first
// linked reference image. Concepts are "asset:<id>" keys, which the preview route serves.
QString gameDisplayCover(const QJsonObject& character, const QJsonArray& assets);

class GameLibrary final : public QWidget {
 public:
  GameLibrary(CatalogWorkspace::Fetch fetch, QTabWidget* tabs);
  void populate(const QJsonObject& overview, const QString& saved);
  QWidget* coverage() const { return coverage_; }
  // The reference ids of the card's References (N) count.
  QStringList referenceIds(const QString& id) const;
  std::function<void(QJsonObject)> write;
  std::function<void(QLabel*, QString)> thumbnail;
  // The References gallery of one game character, and a window with these linked images.
  std::function<void(QString)> gallery;
  std::function<void(QStringList)> openAllImages;
  std::function<void(QString)> openCharacter;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  void select(QString id);
  void open(const QStringList& keys, int start);
  QString imageLabel(const QString& key) const;
  void showPortrait();
  QStringList linkedImages() const;
  void updateImages();
  void updateTraits();
  void refreshAssets();
  void refreshCoverage();
  void editAsset(QString id, bool next);
  void preview(QJsonObject asset);
  void compare();
  void manageRoles();
  void openNode(QTreeWidgetItem* item);
  void addLinks(QTreeWidgetItem* item, const QJsonObject& row);
  void syncLinks(QTableWidget* table, QJsonArray rows);
  QTableWidget* linkEditor(QWidget* parent, QVBoxLayout* layout);
  QJsonArray links(QTableWidget* table) const;
  QString title(QString kind, QString id) const;
  CatalogWorkspace::Fetch fetch_;
  QTabWidget *tabs_, *details_;
  LibraryGrid* grid_;
  QWidget* coverage_;
  QTableWidget *matrix_, *assets_, *inspirations_ = nullptr;
  QTreeWidget* tree_;
  QComboBox *filter_, *role_, *status_;
  QLineEdit *name_, *tags_;
  QPlainTextEdit* notes_;
  QLabel *portrait_, *summary_;
  QHBoxLayout *strip_, *traits_;
  QJsonArray characters_, versions_, refs_, listings_, roles_;
  // cover_ is the stored cover; display_ only what the portrait shows when there is none.
  QString current_, selectedAsset_, cover_, display_;
  QByteArray coverData_;
  bool imagesQueued_ = false;
};
}  // namespace rp::dashboard::private_catalog
