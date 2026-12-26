#pragma once

#include <QHash>
#include <QImage>
#include <QWidget>
#include <memory>

#include "screens/figure_lab/screen/figure_lab_screen.hpp"

class QLabel;
class QListWidget;
class QScrollArea;

namespace rp::dashboard::studio {

struct LineupEntry {
  figure_lab::Subject subject;
  int lock = 0;
  bool side = false;
  bool requested = false;
  QImage image;
  std::optional<figure_lab::ImageFrame> frame;
  QString note;
};

class ArtLineup final : public QWidget {
  Q_OBJECT

 public:
  explicit ArtLineup(figure_lab::FigureLabWidget* lab, QWidget* parent = nullptr);
  void populate();
  void include(const QStringList& ids, bool replace = false);
  void activate();
  void setReference(double cm, double tolerance);
  void resetImages();
  QStringList members() const;
  const LineupEntry* entry(const QString& id) const;

 signals:
  void inspect(const QString& id, int lock, bool side);

 protected:
  bool eventFilter(QObject* object, QEvent* event) override;

 private:
  using Row = std::shared_ptr<LineupEntry>;
  void rebuild();
  void loadVisible();
  void fetch(const Row& row);
  void finished();
  void paintStage(const QRect& dirty);
  int cellWidth() const;
  void captureCurrent();

  figure_lab::FigureLabWidget* lab_;
  QListWidget* list_ = nullptr;
  QScrollArea* scroll_ = nullptr;
  QWidget* stage_ = nullptr;
  QLabel* summary_ = nullptr;
  QHash<QString, Row> rows_;
  QStringList order_;
  double reference_ = 0;
  double tolerance_ = 0.03;
  int in_flight_ = 0;
};
}  // namespace rp::dashboard::studio
