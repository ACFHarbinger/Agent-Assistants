#pragma once
// Figure Lab trait map: game characters counted per cell of two card fields (from the cards
// only, GET /figure-lab/traitmap). Colour is the count on one sequential hue, light to dark.
// A cell with nobody in it is drawn hatched with a dashed outline, so a gap never reads as
// "a small count". Cards that are null or TBD on either field are counted beside the grid by
// the screen, never placed in a cell.

#include <QColor>
#include <QPoint>
#include <QStringList>
#include <QWidget>

#include <optional>

#include "screens/figure_lab/screen/figure_lab_api.hpp"

namespace rp::dashboard::figure_lab {

class TraitMapGrid : public QWidget {
  Q_OBJECT

 public:
  explicit TraitMapGrid(QWidget* parent = nullptr);

  void setMap(const TraitMap& map);
  const TraitMap& map() const { return map_; }
  bool hasMap() const { return !map_.xs.isEmpty() && !map_.ys.isEmpty(); }

  // Column and row of the cell under a widget point.
  std::optional<QPair<int, int>> cellAt(const QPoint& pos) const;
  QRect cellRect(int column, int row) const;
  // The ids in a cell (empty for an empty cell).
  QStringList idsAt(int column, int row) const;
  QString tooltipAt(int column, int row) const;

  // Count to colour: blue ramp, the lightest step for 1, the darkest for the map's maximum.
  static QColor countColor(int count, int max_count);

  QSize sizeHint() const override { return {720, 420}; }
  QSize minimumSizeHint() const override { return {320, 200}; }

 signals:
  void cellClicked(const QStringList& ids, const QString& x, const QString& y);

 protected:
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;

 private:
  QRect plotRect() const;

  TraitMap map_;
  std::optional<QPair<int, int>> hover_;
};

}  // namespace rp::dashboard::figure_lab
