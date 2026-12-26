#pragma once

#include <QAbstractScrollArea>
#include <QCache>
#include <QHash>
#include <QImage>
#include <QSet>
#include <memory>

#include "screens/figure_lab/screen/figure_lab_api.hpp"
#include "screens/figure_lab/view3d/anatomy.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QTableWidget;

namespace rp::dashboard::figure_lab { class FigureLabWidget; }

namespace rp::dashboard::studio {

struct ModelPose {
  std::shared_ptr<const figure_lab::FigureMesh> mesh;
  figure_lab::AnatomyMarks marks;
  figure_lab::Anatomy report;
  quint64 serial = 0;
};

struct ModelMember {
  figure_lab::Subject subject;
  QString sourceHash;
  int variant = 0;
  ModelPose pose;
  std::optional<ModelPose> before;
  QString status;
  bool pending = true;
  bool busy = false;
  quint64 generation = 0;
};
using Member = std::shared_ptr<ModelMember>;

enum class Overlay { Off, Contour, Silhouette, Before };

// The scroll area projects only visible tiles. Even the 1 mm zoom level
// never needs a full-cast or multi-thousand-pixel-tall backing image.
class ModelStage final : public QAbstractScrollArea {
  Q_OBJECT

 public:
  explicit ModelStage(QWidget* parent);
  void setMembers(QList<Member> members, const QString& current, const QString& baseline);
  void setCamera(int yaw, int zoom, Overlay overlay, figure_lab::Station station);
  void centreOn(const QString& id);

 signals:
  void selected(const QString& id);
  void marked(const QString& id, int mm);

 protected:
  void resizeEvent(QResizeEvent*) override;
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void mouseDoubleClickEvent(QMouseEvent*) override;
  void scrollContentsBy(int, int) override;

 private:
  void layoutStage();
  void drawTile(QPainter& painter, const Member& member, const QRect& clip, int centre);
  int indexAt(int x) const;
  QList<Member> rows_;
  Member baseline_;
  QString current_;
  int yaw_ = 0, zoom_ = 1, stride_ = 0, ground_ = 0;
  double ppm_ = 0;
  Overlay overlay_ = Overlay::Off;
  figure_lab::Station station_ = figure_lab::Station::Bust;
  QCache<QString, QImage> tiles_{48 * 1024};
  QSet<QString> rendering_;
};

class ModelLineup final : public QWidget {
  Q_OBJECT

 public:
  ModelLineup(figure_lab::FigureLabWidget* lab, QWidget* parent);
  void populate();
  void activate(const QStringList& ids = {});
  void follow(const QString& id);
  void calibrate(const QString& id, int variant);
  void include(const QStringList& ids, bool replace = false);
  Member member(const QString& id) const { return members_.value(id); }
  QStringList members() const { return order_; }

 signals:
  void inspect(const QString& id);
  void measured(const QString& id);

 protected:
  void showEvent(QShowEvent*) override;

 private:
  void rebuild();
  void select(const QString& id);
  void changeVariant(int index);
  void loadNext();
  void load(const Member& member);
  void process(const Member& member, QByteArray bytes = {});
  void finish(const Member& member);
  void measure(const Member& member);
  void refresh();
  void refreshTable();
  void refreshEditor();
  void updateCamera();
  void place(const QString& id, int mm);
  void buildControls();
  void buildViewer();
  Member current() const { return member(current_); }
  figure_lab::Station station() const;

  figure_lab::FigureLabWidget* lab_;
  QListWidget* list_ = nullptr;
  QComboBox *variant_, *station_, *reference_, *view_, *overlay_, *zoom_;
  QSpinBox *headwear_, *heel_, *mark_, *yaw_;
  QCheckBox *confirm_, *metres_;
  QWidget* editor_;
  QLabel *status_, *summary_, *hint_, *dimensions_;
  ModelStage* stage_;
  QTableWidget* table_;
  QHash<QString, Member> members_;
  QStringList order_;
  QString current_;
  int active_ = 0;
  quint64 serial_ = 0;
};
}  // namespace rp::dashboard::studio
