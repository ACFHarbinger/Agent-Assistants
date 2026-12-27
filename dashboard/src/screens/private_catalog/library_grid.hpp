#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QMenu;
class QLineEdit;
class QPushButton;
class QScrollArea;

namespace rp::dashboard::private_catalog {

class LibraryGrid : public QWidget {
 public:
  LibraryGrid(QString kind, QWidget* parent);

  void clearFilters();
  void setRows(QJsonArray rows);
  void setSelected(QString id);
  // Shows the state of the "based on" toggle without reporting it as a click.
  void setBasedOn(bool on);

  std::function<void(QString)> selected;
  std::function<void(QString)> gallery, remove;
  std::function<void()> add, importDir;
  std::function<void(int)> reset;
  std::function<void(bool)> basedOn;
  std::function<void(QMenu*, QString, QString)> imageActions;
  std::function<void(QLabel*, QString)> thumbnail;
  // Double-click on an image: a gallery tile (its id and name) or an entry's cover.
  std::function<void(QString, QString)> opened;

 protected:
  bool eventFilter(QObject* object, QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

 private:
  void filterRows();
  void layoutVisible();
  QPushButton* makeCard(const QJsonObject& row);

  const QString kind_;
  const bool images_;
  QString selectedId_;
  QJsonArray rows_;
  QList<QJsonObject> filtered_;
  QHash<int, QPushButton*> visible_;
  QLineEdit* search_;
  QLabel* stats_;
  QPushButton* reset_ = nullptr;
  QCheckBox* basedOn_ = nullptr;
  QComboBox *type_ = nullptr, *status_ = nullptr, *role_ = nullptr, *sort_ = nullptr, *order_ = nullptr;
  QWidget* filters_ = nullptr;
  QScrollArea* scroll_;
  // The last layout: from one line of cards to the next, the cards in a line, and the scroll value.
  int stride_ = 0, columns_ = 1, top_ = 0;
  bool placing_ = false;
  // Where a person scrolled to: the first card of the line at the top, and how much of that line
  // is above the view.
  struct Place {
    int card = 0;
    double part = 0;
    bool end = false;
  } place_;
};

}  // namespace rp::dashboard::private_catalog
