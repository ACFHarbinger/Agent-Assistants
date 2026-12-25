#pragma once

// Radar overlay: one character's trait and size profile over her nearest
// look-alikes. Cards only.

#include <QString>
#include <QWidget>

#include "screens/cast/cast_types.hpp"

namespace rp::dashboard::cast {

class RadarChart : public QWidget {
  Q_OBJECT

 public:
  explicit RadarChart(QWidget* parent = nullptr);

  void set_radar(const Radar& radar);
  const Radar& radar() const { return radar_; }
  void set_selected(const QString& id);

  QSize sizeHint() const override { return {320, 280}; }
  QSize minimumSizeHint() const override { return {220, 200}; }

 signals:
  void region_picked(const QString& id, const QString& axis);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;

 private:
  Radar radar_;
  QString selected_;
};

}  // namespace rp::dashboard::cast
