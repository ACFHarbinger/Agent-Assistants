#pragma once
// Figure Lab M4 panel: proxy, blend, handoff, held-out angle, lighting, pose ghost,
// wire vs texture, synced yaw, cast ripple, mannequins and plate export.
// Every control reads live measurements or says the mark is missing. Nothing writes a card.

#include <QImage>
#include <QWidget>

#include <array>
#include <optional>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/m4.hpp"
#include "screens/figure_lab/screen/figure_lab_api.hpp"

class QLabel;
class QComboBox;
class QPushButton;
class QSlider;
class QCheckBox;
class QTabWidget;

namespace rp::dashboard::figure_lab {

struct M4Live {
  QString id;
  CardTargets targets;
  FigureProfile profile;
  ViewReadings read2d;
  ViewReadings read3d;
  QImage concept_image;
  QImage preview;
  QImage model;
  std::vector<QImage> turnaround;
  std::vector<Subject> subjects;
  std::optional<double> model_height;
  bool has_side = false;
  bool has_model = false;
  bool line_layer = false;
  QString pose2d;
  QString form;
  QString empty_x;
  QString empty_y;
};

class M4Panel : public QWidget {
  Q_OBJECT

 public:
  explicit M4Panel(QWidget* parent = nullptr);

  void setLive(const M4Live& live);
  void setEmptyCell(const QString& x, const QString& y);
  M4Live live() const { return live_; }
  QLabel* status() const { return status_; }
  QTabWidget* tabs() const { return tabs_; }

  void captureReference(int slot);
  void applyBlend();
  void matchReference();
  void exportHandoff();
  void exportPlates();
  void placeMannequin();

  QString lastHandoffNote() const { return last_handoff_; }
  QString lastPlateDir() const { return last_plate_dir_; }
  bool lastHandoffWroteCard() const { return false; }

 signals:
  void profileEdited(FigureProfile profile);
  void lightChanged(int preset);
  void yawChanged(double yaw_deg);
  void wireChanged(bool on);
  void posterizeChanged(bool on);
  void saveHandoffProposal(QString note);

 private:
  void rebuild();
  MeasuredSpans live_spans() const;
  QWidget* build_proxy();
  QWidget* build_blend();
  QWidget* build_look();
  QWidget* build_cast();

  M4Live live_;
  std::array<BlendRef, 3> refs_{};
  FigureProfile before_{};
  QString last_handoff_;
  QString last_plate_dir_;
  double blend_b_ = 0.0;
  double yaw_ = 0.0;
  double height_div_ = 0.5;
  int light_ = 0;
  bool wire_ = false;
  bool posterize_ = false;

  QTabWidget* tabs_ = nullptr;
  QLabel* status_ = nullptr;
  QLabel* proxy_ = nullptr;
  QLabel* blend_ = nullptr;
  QLabel* look_ = nullptr;
  QLabel* cast_ = nullptr;
  QLabel* proxy_view_ = nullptr;
  QSlider* blend_slider_ = nullptr;
  QSlider* yaw_slider_ = nullptr;
  QSlider* div_slider_ = nullptr;
  QComboBox* light_box_ = nullptr;
  QComboBox* match_box_ = nullptr;
  QCheckBox* wire_box_ = nullptr;
  QCheckBox* poster_box_ = nullptr;
};

}  // namespace rp::dashboard::figure_lab
