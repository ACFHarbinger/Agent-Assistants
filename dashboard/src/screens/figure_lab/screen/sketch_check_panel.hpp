#pragma once
// Figure Lab Sketch Proportion Check (HITL-DASH): human-first manual landmarking over a
// local sketch image, compared against the selected character card's target ratios.
// Zero auto-detection, zero auto-correction, zero image warping.

#include <QImage>
#include <QPointF>
#include <QString>
#include <QVector>
#include <QWidget>

#include <array>
#include <optional>

#include "screens/figure_lab/core/sketch_proportion.hpp"
#include "screens/figure_lab/screen/figure_lab_api.hpp"

class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QMouseEvent;
class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QTableWidget;
class QWheelEvent;

namespace rp::dashboard::figure_lab {

class SketchCanvas final : public QWidget {
  Q_OBJECT

 public:
  explicit SketchCanvas(QWidget* parent = nullptr);

  void set_image(const QImage& image);
  bool has_image() const { return !image_.isNull(); }
  QImage image() const { return image_; }

  void set_model(const SketchProportionModel* model);
  void set_targets(const CardProportionTargets& targets);
  void set_active_landmark(SketchLandmark lm);
  SketchLandmark active_landmark() const { return active_; }
  void set_ruler_guide(bool on);
  bool ruler_guide() const { return ruler_guide_; }

  void fit_to_view();
  QPointF image_to_widget(QPointF img_pos) const;
  QPointF widget_to_image(QPointF widget_pos) const;

  QSize sizeHint() const override { return {520, 620}; }
  QSize minimumSizeHint() const override { return {260, 260}; }

 signals:
  void landmarkPlaced(SketchLandmark lm, double x, double y);
  void bandPlacedWithSpan(SketchLandmark lm, double center_x, double y, double left_x,
                          double right_x);
  void bandSpanEdited(SketchLandmark lm, double left_x, double right_x);
  void landmarkCleared(SketchLandmark lm);
  void fileDropped(const QString& path);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  enum class DragMode { None, Pan, MovePoint, SpanCreate, SpanLeft, SpanRight };
  struct Hit {
    DragMode mode = DragMode::None;
    SketchLandmark lm = SketchLandmark::Crown;
  };

  Hit hit_test(QPointF widget_pos) const;
  void zoom_about(double new_zoom, QPointF anchor);
  void paint_ruler(QPainter& p, const SketchMark& crown, const SketchMark& heel) const;
  void paint_landmarks(QPainter& p) const;

  QImage image_;
  const SketchProportionModel* model_ = nullptr;
  CardProportionTargets targets_;
  SketchLandmark active_ = SketchLandmark::Crown;
  bool ruler_guide_ = true;

  double zoom_ = 1.0;
  QPointF offset_;
  bool fitted_ = true;

  DragMode drag_mode_ = DragMode::None;
  SketchLandmark drag_lm_ = SketchLandmark::Crown;
  QPointF press_widget_;
  QPointF press_img_;
  QPointF last_widget_;
  std::optional<QPointF> drag_preview_end_;
};

class SketchCheckPanel final : public QWidget {
  Q_OBJECT

 public:
  explicit SketchCheckPanel(QWidget* parent = nullptr);

  void set_subjects(const QVector<Subject>& subjects);
  bool select_card(const QString& id);
  QString selected_card_id() const;
  const Subject* selected_subject() const;

  bool load_sketch_file(const QString& path);
  void set_sketch_image(const QImage& image, const QString& label = QString());

  void set_active_landmark(SketchLandmark lm);
  SketchLandmark active_landmark() const { return active_; }
  void place_landmark(SketchLandmark lm, double x, double y);
  void place_band_with_span(SketchLandmark lm, double center_x, double y, double left_x,
                            double right_x);
  void set_band_span(SketchLandmark lm, double left_x, double right_x);
  void clear_landmark(SketchLandmark lm);
  void clear_all_landmarks();
  bool undo_landmark();

  void set_ruler_guide(bool on);
  bool ruler_guide() const;
  void set_auto_advance(bool on);
  bool auto_advance() const;

  const SketchProportionModel& model() const { return model_; }
  SketchProportionReport report() const;

  // Exposed for smoke tests and layout inspection.
  SketchCanvas* canvas() const { return canvas_; }
  QComboBox* card_combo() const { return card_combo_; }
  QPushButton* open_button() const { return open_btn_; }
  QPushButton* undo_button() const { return undo_btn_; }
  QPushButton* clear_button() const { return clear_btn_; }
  QCheckBox* ruler_checkbox() const { return ruler_box_; }
  QTableWidget* delta_table() const { return table_; }
  QLabel* summary_label() const { return readout_summary_; }
  QLabel* card_summary_label() const { return card_summary_; }

 signals:
  void cardSelected(const QString& id);
  void statusMessage(const QString& text);
  void landmarksUpdated();

 private:
  void open_sketch_dialog();
  void refresh_ui();
  void advance_if_enabled();

  QVector<Subject> subjects_;
  int current_index_ = -1;
  QString sketch_label_;
  SketchProportionModel model_;
  SketchLandmark active_ = SketchLandmark::Crown;
  bool auto_advance_ = true;
  bool syncing_card_ = false;

  SketchCanvas* canvas_ = nullptr;
  QComboBox* card_combo_ = nullptr;
  QPushButton* open_btn_ = nullptr;
  QPushButton* fit_btn_ = nullptr;
  QCheckBox* ruler_box_ = nullptr;
  QCheckBox* auto_advance_box_ = nullptr;
  QLabel* active_label_ = nullptr;
  QPushButton* undo_btn_ = nullptr;
  QPushButton* clear_btn_ = nullptr;
  QPushButton* remove_btn_ = nullptr;
  QLabel* sketch_info_ = nullptr;
  QLabel* card_summary_ = nullptr;
  QLabel* readout_summary_ = nullptr;
  QTableWidget* table_ = nullptr;
  std::array<QPushButton*, kSketchLandmarkCount> lm_buttons_{};
};

}  // namespace rp::dashboard::figure_lab
