#pragma once

#include <QWidget>
#include "core/screen.h"

class QComboBox;
class QLabel;
class QStackedWidget;
class QTabBar;
class QDoubleSpinBox;

namespace rp::dashboard::cast { class CastWidget; }
namespace rp::dashboard::figure_lab { class FigureLabWidget; }

namespace rp::dashboard::studio {
class StudioWidget;
class ArtLineup;
class ModelLineup;
class ModelEditor;

class StudioWorkspace final : public QWidget {
  Q_OBJECT

 public:
  enum Page { Measure, Lineup, Boards, Cast, Compare, Models, Edit };
  explicit StudioWorkspace(QWidget* parent = nullptr);
  void attach(const ScreenContext& ctx);
  void activate(const NavigationRequest& request);
  void deactivate();
  void open(Page page);
  StudioWidget* boards() const { return boards_; }
  figure_lab::FigureLabWidget* lab() const { return lab_; }
  cast::CastWidget* castView() const { return cast_; }
  ArtLineup* lineup() const { return lineup_; }
  ModelLineup* models() const { return models_; }
  ModelEditor* editor() const { return editor_; }

 private:
  void populate();
  void pick(const QString& id);
  void selected(const QString& id);
  void changePage(int index);
  void updateReference();

  QComboBox* picker_;
  QComboBox* reference_;
  QDoubleSpinBox* tolerance_;
  QLabel* target_;
  QTabBar* tabs_;
  QStackedWidget* stack_;
  figure_lab::FigureLabWidget* lab_;
  ArtLineup* lineup_;
  ModelLineup* models_;
  ModelEditor* editor_;
  StudioWidget* boards_;
  cast::CastWidget* cast_;
  QStringList pending_;
  QStringList pending_models_;
  bool safe_ = false;
  bool boards_loaded_ = false;
  bool cast_loaded_ = false;
  bool from_board_ = false;
};
}  // namespace rp::dashboard::studio
