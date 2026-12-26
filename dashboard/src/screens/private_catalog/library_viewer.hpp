#pragma once

#include <QByteArray>
#include <QDialog>
#include <QImage>
#include <QList>
#include <QString>

#include <functional>

#include "private_catalog_workspace.hpp"
#include "ui/frame/background_job.hpp"

class QLabel;
class QPushButton;
class QScrollArea;

namespace rp::dashboard::private_catalog {

// One image to show: a catalog reference or cover by id, or bytes that are not saved yet.
struct LibraryViewItem {
  QString id;
  QString label;
  QByteArray data;
};

// Full-window image preview, modelled on Image-Toolkit's: opens maximized and fitted,
// cycles through its items, and zooms, rotates and copies.
class LibraryViewer : public QDialog {
 public:
  LibraryViewer(CatalogWorkspace::Fetch fetch, QList<LibraryViewItem> items, int index,
                QWidget* parent);

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  enum class Fit { Window, Width, Height, None };
  void load();
  void show_bytes(const QByteArray& bytes);
  void render();
  void step(int by);
  void zoom_by(double delta);
  void fit(Fit mode);
  void rotate(int degrees);

  CatalogWorkspace::Fetch fetch_;
  const QList<LibraryViewItem> items_;
  int index_;
  int request_ = 0;
  int rotation_ = 0;
  double zoom_ = 1.0;
  Fit fit_ = Fit::Window;
  QImage image_;
  common::BackgroundJob decode_job_, scale_job_;
  QLabel* canvas_;
  QScrollArea* scroll_;
  QPushButton *previous_, *next_;
};

}  // namespace rp::dashboard::private_catalog
