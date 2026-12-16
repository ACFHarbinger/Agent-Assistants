#pragma once
#include "private_catalog_workspace.hpp"

#include <QComboBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTreeWidget>

class QVBoxLayout;
namespace rp::dashboard::private_catalog {
class LibraryGrid;

class GameLibrary final : public QWidget {
 public:
  GameLibrary(CatalogWorkspace::Fetch fetch, QTabWidget* tabs);
  void populate(const QJsonObject& overview, const QString& saved);
  QWidget* coverage() const { return coverage_; }
  std::function<void(QJsonObject)> write;
  std::function<void(QLabel*, QString)> thumbnail;
  std::function<void(QStringList)> view;
  std::function<void(QString)> openCharacter;

 private:
  void select(QString id);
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
  QJsonArray characters_, versions_, refs_, listings_, roles_;
  QString current_, selectedAsset_, cover_;
  QByteArray coverData_;
};
}  // namespace rp::dashboard::private_catalog
