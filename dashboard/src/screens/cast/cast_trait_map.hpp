#pragma once

// Trait map: height class × build from cards. Empty cells stay hatched. A hollow
// ring marks an empty cell that partial cards could still fill; possible matches
// are listed per cell and never summed.

#include <QPair>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <optional>

#include "screens/cast/cast_types.hpp"

namespace rp::dashboard::cast {

class TraitMapGrid : public QWidget {
  Q_OBJECT

 public:
  explicit TraitMapGrid(QWidget* parent = nullptr);

  void set_map(const TraitMap& map);
  void set_overlay(const LibraryView& library, int dial);
  const TraitMap& map() const { return map_; }
  void set_selected(const QString& id);
  QString selected_id() const { return selected_; }
  int dial() const { return dial_; }
  bool has_overlay() const { return !library_.cells.empty(); }

  QSize sizeHint() const override { return {520, 280}; }
  QSize minimumSizeHint() const override { return {280, 180}; }

 signals:
  void cell_picked(const QStringList& ids, const QString& x, const QString& y);
  void ring_picked(const QStringList& ids, const QString& x, const QString& y,
                   const QStringList& settle);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;

 private:
  QRect plot_rect() const;
  QRect cell_rect(int column, int row) const;
  std::optional<QPair<int, int>> cell_at(const QPoint& pos) const;

  TraitMap map_;
  LibraryView library_;
  int dial_ = 50;
  QString selected_;
  std::optional<QPair<int, int>> hover_;
};

}  // namespace rp::dashboard::cast
