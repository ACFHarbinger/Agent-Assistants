#pragma once

#include <QWidget>
#include "screens/studio/card_review.hpp"
#include "screens/studio/model_lineup.hpp"
#include "screens/studio/studio_glb.hpp"

class QDoubleSpinBox;
class QPushButton;
class QSlider;
class QTimer;

namespace rp::dashboard::studio {

class ModelEditor final : public QWidget {
  Q_OBJECT

 public:
  ModelEditor(figure_lab::FigureLabWidget* lab, ModelLineup* lineup, QWidget* parent = nullptr);
  void setTransport(StudioTransport send) { transport_ = std::move(send); }
  void activate(bool reload = false);
  void openLocal(const QString& path, bool fromBlender = false);
  void exportTo(const QString& target, bool blender);
  bool ready() const;
  const StudioGlb& source() const { return source_; }
  const Transfer& handoff() const { return handoff_; }
  const figure_lab::ProportionEdit& edit() const { return edit_; }

 signals:
  void calibrate(const QString& id, int variant);
  void cardSaved();

 private:
  void buildControls();
  void loadVariant(int variant);
  void load(std::function<StudioGlb()> read, const QString& label, bool local);
  void install(StudioGlb source, ModelPose pose, const QString& label, bool local);
  void clear(const QString& reason);
  void change();
  void preview();
  void updateView();
  void updateActions();
  void setProfile(const figure_lab::FigureProfile& profile);
  void review();
  void chooseExport(bool blender);
  QString draftKey() const;

  figure_lab::FigureLabWidget* lab_;
  ModelLineup* lineup_;
  ModelStage* stage_;
  StudioTransport transport_;
  StudioGlb source_;
  figure_lab::ProportionEdit edit_;
  figure_lab::FigureProfile initial_;
  figure_lab::Station focus_ = figure_lab::Station::Bust;
  struct Draft {
    figure_lab::FigureProfile profile;
    std::array<double, 3> baseline;
  };
  QHash<QString, Draft> drafts_;
  Member original_, adjusted_;
  Transfer handoff_;
  QString id_, url_, label_, handoffSource_;
  quint64 generation_ = 0, serial_ = 0, inherited_ = 0;
  bool running_ = false, pending_ = false, loading_ = false, exporting_ = false, syncing_ = false;

  QComboBox *variant_, *camera_, *compare_, *task_, *zoom_;
  QWidget* controls_;
  std::array<QSlider*, 7> sliders_{};
  std::array<QDoubleSpinBox*, 7> fields_{};
  std::array<QDoubleSpinBox*, 3> centres_{};
  QTimer* timer_;
  QPushButton *export_, *handoffButton_, *import_, *card_, *calibrate_, *reset_, *useLab_;
  QLabel *status_, *caption_, *dimensions_;
};
}  // namespace rp::dashboard::studio
