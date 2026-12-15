#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;

namespace rp::dashboard::private_catalog {

class LibraryTags final : public QWidget {
 public:
  explicit LibraryTags(QWidget* parent);
  void populate(const QJsonObject& categories, const QJsonArray& listings);
  std::function<void(QJsonObject)> write;

 private:
  void filterTags();
  void showMatches();
  void validate();

  struct Entry {
    QString name, kind;
  };
  QMap<QString, QMap<QString, QList<Entry>>> index_;
  QListWidget* categories_;
  QTableWidget *tags_, *matches_;
  QLabel *summary_, *selection_;
  QLineEdit *search_, *newCategory_, *newTag_;
  QComboBox* target_;
  QPushButton *addCategory_, *addTag_;
};

}  // namespace rp::dashboard::private_catalog
