#pragma once

// Counts, age bands, gaps and crowding, diversity, and what to design next.

#include <QJsonValue>
#include <QStringList>

#include "screens/cast/cast_types.hpp"
#include "screens/cast/cast_view_base.hpp"

class QComboBox;
class QLabel;
class QSlider;
class QTableWidget;

namespace rp::dashboard::cast {

class BarChart;
class Legend;
class TraitMapGrid;

class OverviewView : public ViewBase {
  Q_OBJECT

 public:
  explicit OverviewView(QWidget* parent = nullptr);

  void set_data(const Meta& meta, const View& view);
  void set_selected(const QString& id) override;
  void set_count_field(const QString& path);
  QString count_field() const;
  void reset_layout();
  QTableWidget* take() const { return take_; }
  QTableWidget* avoid() const { return avoid_; }

 signals:
  void sketch_requested(const QString& path, const QJsonValue& value);

 private:
  void fill_counts();
  void fill_gaps();
  void fill_diversity();
  void fill_next();
  void fill_trait_map();
  void fill_representation();

  Meta meta_;
  View view_;
  Legend* legend_ = nullptr;
  QLabel* tile_values_[5] = {};
  BarChart* ages_ = nullptr;
  QLabel* ages_note_ = nullptr;
  BarChart* true_ages_ = nullptr;
  QLabel* true_ages_note_ = nullptr;
  QComboBox* count_field_ = nullptr;
  BarChart* counts_ = nullptr;
  QTableWidget* gaps_ = nullptr;
  BarChart* diversity_ = nullptr;
  QTableWidget* take_ = nullptr;
  QTableWidget* avoid_ = nullptr;
  QLabel* next_note_ = nullptr;
  TraitMapGrid* trait_map_ = nullptr;
  QLabel* trait_note_ = nullptr;
  QComboBox* representation_field_ = nullptr;
  BarChart* representation_ = nullptr;
  QLabel* representation_note_ = nullptr;
  QComboBox* map_window_ = nullptr;
  QSlider* explore_dial_ = nullptr;
  QLabel* library_note_ = nullptr;

 signals:
  void studio_ids_requested(const QStringList& ids);
};

}  // namespace rp::dashboard::cast
