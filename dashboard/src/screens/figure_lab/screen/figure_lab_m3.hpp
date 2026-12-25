#pragma once
// Figure Lab M3 panel: adjust, compare, lineup and versions. Every control reads live
// measurements or says the mark is missing. Nothing here writes a card.

#include <QImage>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/m3.hpp"
#include "screens/figure_lab/screen/figure_lab_api.hpp"

class QLabel;
class QComboBox;
class QPushButton;
class QSlider;
class QCheckBox;
class QTabWidget;

namespace rp::dashboard::figure_lab {

struct M3Live {
  QString id;
  CardTargets targets;
  FigureProfile profile;
  ViewReadings read2d;
  ViewReadings read3d;
  QImage concept_image;
  QImage preview;
  QImage model;
  std::vector<QImage> turnaround;  // 5 views; empty image = missing
  std::vector<Subject> subjects;
  std::optional<double> model_height;
  double station = 0.62;
  bool has_side = false;
  bool parts_mesh = false;
  QString pose2d;
  QString form;
};

class M3Panel : public QWidget {
  Q_OBJECT

 public:
  explicit M3Panel(QWidget* parent = nullptr);

  void setLive(const M3Live& live);
  void applyProfile(const FigureProfile& profile);
  FigureProfile profile() const { return live_.profile; }
  SnapshotBank& snapshots() { return snaps_; }
  QLabel* status() const { return status_; }
  QTabWidget* tabs() const { return tabs_; }

  void stash(int slot);
  void recall(int slot);
  void snapGrade();
  void copyStation();

 signals:
  void profileEdited(FigureProfile profile);
  void stationCopied(double station);
  void neighbourChosen(QString id);
  void focalChanged(int preset);  // 0 ortho, 1 game, 2 portrait
  void restoreView();

 private:
  void rebuild();
  QWidget* build_adjust();
  QWidget* build_compare();
  QWidget* build_lineup();
  QWidget* build_versions();

  M3Live live_;
  SnapshotBank snaps_;
  CoupleMode couple_ = CoupleMode::None;
  PinSet pins_{};
  HeightMode height_mode_ = HeightMode::Real;
  WipeState wipe_{};
  QString peg_ = QStringLiteral("crown");
  QString bookmark_ = QStringLiteral("full figure");
  FocalPreset focal_ = FocalPreset::Orthographic;
  QString neighbour_;

  QTabWidget* tabs_ = nullptr;
  QLabel* status_ = nullptr;
  QLabel* adjust_ = nullptr;
  QLabel* compare_ = nullptr;
  QLabel* lineup_ = nullptr;
  QLabel* versions_ = nullptr;
  QLabel* squint_ = nullptr;
  QLabel* turnaround_ = nullptr;
  QLabel* wipe_view_ = nullptr;
  QLabel* light_ = nullptr;
  QSlider* wipe_slider_ = nullptr;
  QSlider* onion_ = nullptr;
  QComboBox* neighbour_box_ = nullptr;
  QComboBox* focal_box_ = nullptr;
  QComboBox* peg_box_ = nullptr;
  QComboBox* bookmark_box_ = nullptr;
  QCheckBox* same_height_ = nullptr;
  QCheckBox* contour_ = nullptr;
  QCheckBox* silhouette_ = nullptr;
  QCheckBox* adjacent_ = nullptr;
};

}  // namespace rp::dashboard::figure_lab
