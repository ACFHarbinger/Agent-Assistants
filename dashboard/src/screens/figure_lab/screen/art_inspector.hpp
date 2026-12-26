#pragma once

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;

namespace rp::dashboard::figure_lab {
class FigureCanvas2D;
class FigureLabWidget;

class ArtInspector final : public QWidget {
 public:
  ArtInspector(FigureLabWidget* lab, QComboBox* models);
  void setActive(bool active);
  void setTolerance(double tolerance);
  void refresh();

 private:
  void project();
  void loadGuides(const QString& key);
  void saveGuides() const;

  FigureLabWidget* lab_;
  FigureCanvas2D* canvas_;
  QComboBox* models_;
  QComboBox* mesh_;
  QCheckBox* overlay_;
  QSlider* opacity_;
  QLabel* alignment_;
  QLabel* height_;
  QLabel* units_;
  QLabel* bands_;
  bool active_ = false;
  bool side_ = false;
  quint64 generation_ = 0;
  double tolerance_ = 0.03;
  QString key_;
};
}  // namespace rp::dashboard::figure_lab
