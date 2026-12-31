#pragma once

// Cast map, similarity matrix and the closest pairs.

#include "screens/cast/cast_types.hpp"
#include "screens/cast/cast_view_base.hpp"

class QLabel;
class QSplitter;
class QTableWidget;
class QTabWidget;

namespace rp::dashboard::cast {

class Legend;
class MatrixChart;
class MatrixKey;
class RadarChart;
class ScatterChart;

class LookalikesView : public ViewBase {
  Q_OBJECT

 public:
  explicit LookalikesView(QWidget* parent = nullptr);

  void set_data(const Meta& meta, const View& view);
  void set_radar(const Radar& radar);
  void set_selected(const QString& id) override;
  RadarChart* radar() const { return radar_; }
  void show_subtab(const QString& key);
  QString current_subtab_key() const;
  void reset_layout();

  ScatterChart* map() const { return map_; }
  MatrixChart* matrix() const { return matrix_; }
  QTableWidget* pairs() const { return pairs_; }
  MatrixKey* key() const { return key_; }

 private:
  QSplitter* splitter_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  Legend* legend_ = nullptr;
  ScatterChart* map_ = nullptr;
  MatrixChart* matrix_ = nullptr;
  MatrixKey* key_ = nullptr;
  QTableWidget* pairs_ = nullptr;
  QLabel* map_note_ = nullptr;
  QLabel* pairs_note_ = nullptr;
  RadarChart* radar_ = nullptr;
  QLabel* radar_note_ = nullptr;

 signals:
  void radar_region_picked(const QString& id, const QString& axis);
};

}  // namespace rp::dashboard::cast
