#include "screens/figure_lab/screen/sketch_check_panel.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::figure_lab {
namespace {

constexpr double kHitRadiusPx = 11.0;
constexpr double kSpanDragThresholdPx = 7.0;

QColor landmark_color(SketchLandmark lm) {
  switch (lm) {
    case SketchLandmark::Crown:
    case SketchLandmark::Heel:
      return QColor(0xf5, 0xb0, 0x41);  // gold stature anchors
    case SketchLandmark::Chin:
      return QColor(0x58, 0xd6, 0x8d);  // green head boundary
    case SketchLandmark::LeftShoulder:
    case SketchLandmark::RightShoulder:
      return QColor(0x5d, 0xad, 0xe2);  // sky blue shoulders
    case SketchLandmark::Bust:
    case SketchLandmark::Waist:
    case SketchLandmark::Hip:
      return QColor(0xe7, 0x4c, 0x3c);  // coral torso bands
    case SketchLandmark::Crotch:
    case SketchLandmark::Knee:
      return QColor(0xaf, 0x7a, 0xc5);  // lavender lower-body joints
  }
  return QColor(0xec, 0xf0, 0xf1);
}

QString q_pct(double v, int decimals = 1) { return QString::number(v, 'f', decimals); }

QString format_measured_cell(const ProportionDeltaRow& row) {
  if (!row.measured) return QStringLiteral("—");
  if (row.unit == "%H") {
    QString out = QStringLiteral("%1 %H").arg(q_pct(*row.measured, 1));
    if (row.measured_cm) out += QStringLiteral(" (%1 cm)").arg(q_pct(*row.measured_cm, 1));
    return out;
  }
  return QStringLiteral("%1x").arg(q_pct(*row.measured, 2));
}

QString format_target_cell(const ProportionDeltaRow& row) {
  if (!row.target) return QStringLiteral("no target");
  if (row.unit == "%H") return QStringLiteral("%1 %H").arg(q_pct(*row.target, 1));
  return QStringLiteral("%1x").arg(q_pct(*row.target, 2));
}

QString format_delta_cell(const ProportionDeltaRow& row) {
  if (!row.delta) {
    return row.status_note.empty() ? QStringLiteral("—") : QString::fromStdString(row.status_note);
  }
  if (row.unit == "%H") return QString::fromStdString(format_signed_pct_h(*row.delta));
  return QString::fromStdString(format_signed_ratio(*row.delta));
}

}  // namespace

// ---- SketchCanvas --------------------------------------------------------------------------

SketchCanvas::SketchCanvas(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureLabSketchCanvas"));
  setAcceptDrops(true);
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
}

void SketchCanvas::set_image(const QImage& image) {
  image_ = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  fitted_ = true;
  fit_to_view();
  update();
}

void SketchCanvas::set_model(const SketchProportionModel* model) {
  model_ = model;
  update();
}

void SketchCanvas::set_targets(const CardProportionTargets& targets) {
  targets_ = targets;
  update();
}

void SketchCanvas::set_active_landmark(SketchLandmark lm) {
  active_ = lm;
  update();
}

void SketchCanvas::set_ruler_guide(bool on) {
  ruler_guide_ = on;
  update();
}

void SketchCanvas::fit_to_view() {
  fitted_ = true;
  if (image_.isNull() || width() <= 4 || height() <= 4) {
    zoom_ = 1.0;
    offset_ = QPointF(0.0, 0.0);
    update();
    return;
  }
  const double pad = 16.0;
  const double zx = (width() - 2.0 * pad) / static_cast<double>(image_.width());
  const double zy = (height() - 2.0 * pad) / static_cast<double>(image_.height());
  zoom_ = std::clamp(std::min(zx, zy), 0.05, 8.0);
  const double drawn_w = image_.width() * zoom_;
  const double drawn_h = image_.height() * zoom_;
  offset_ = QPointF(0.5 * (width() - drawn_w), 0.5 * (height() - drawn_h));
  update();
}

QPointF SketchCanvas::image_to_widget(QPointF img_pos) const {
  return QPointF(offset_.x() + img_pos.x() * zoom_, offset_.y() + img_pos.y() * zoom_);
}

QPointF SketchCanvas::widget_to_image(QPointF widget_pos) const {
  if (zoom_ <= 0.0) return {};
  return QPointF((widget_pos.x() - offset_.x()) / zoom_, (widget_pos.y() - offset_.y()) / zoom_);
}

void SketchCanvas::zoom_about(double new_zoom, QPointF anchor) {
  const double clamped = std::clamp(new_zoom, 0.1, 12.0);
  const QPointF before = widget_to_image(anchor);
  zoom_ = clamped;
  fitted_ = false;
  offset_ = QPointF(anchor.x() - before.x() * zoom_, anchor.y() - before.y() * zoom_);
  update();
}

SketchCanvas::Hit SketchCanvas::hit_test(QPointF widget_pos) const {
  if (!model_) return {};
  // Check span edge ticks first for Bust/Waist/Hip so dragging edges doesn't fight center point.
  for (SketchLandmark lm : {SketchLandmark::Bust, SketchLandmark::Waist, SketchLandmark::Hip}) {
    const SketchMark& m = model_->mark(lm);
    if (!m.has_span()) continue;
    const QPointF wl = image_to_widget(QPointF(*m.span_left_x, m.y));
    const QPointF wr = image_to_widget(QPointF(*m.span_right_x, m.y));
    if (std::hypot(widget_pos.x() - wl.x(), widget_pos.y() - wl.y()) <= kHitRadiusPx) {
      return {DragMode::SpanLeft, lm};
    }
    if (std::hypot(widget_pos.x() - wr.x(), widget_pos.y() - wr.y()) <= kHitRadiusPx) {
      return {DragMode::SpanRight, lm};
    }
  }
  for (SketchLandmark lm : kSketchLandmarks) {
    const SketchMark& m = model_->mark(lm);
    if (!m.placed) continue;
    const QPointF wp = image_to_widget(QPointF(m.x, m.y));
    if (std::hypot(widget_pos.x() - wp.x(), widget_pos.y() - wp.y()) <= kHitRadiusPx) {
      return {DragMode::MovePoint, lm};
    }
  }
  return {};
}

void SketchCanvas::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if (fitted_) fit_to_view();
}

void SketchCanvas::mousePressEvent(QMouseEvent* event) {
  if (image_.isNull()) {
    QWidget::mousePressEvent(event);
    return;
  }
  const QPointF pos = event->position();
  if (event->button() == Qt::MiddleButton ||
      (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier))) {
    drag_mode_ = DragMode::Pan;
    last_widget_ = pos;
    event->accept();
    return;
  }
  if (event->button() == Qt::RightButton) {
    const Hit hit = hit_test(pos);
    if (hit.mode != DragMode::None) emit landmarkCleared(hit.lm);
    event->accept();
    return;
  }
  if (event->button() == Qt::LeftButton) {
    const Hit hit = hit_test(pos);
    if (hit.mode != DragMode::None) {
      drag_mode_ = hit.mode;
      drag_lm_ = hit.lm;
      press_widget_ = pos;
      press_img_ = widget_to_image(pos);
      event->accept();
      return;
    }
    drag_mode_ = DragMode::SpanCreate;
    drag_lm_ = active_;
    press_widget_ = pos;
    press_img_ = widget_to_image(pos);
    drag_preview_end_.reset();
    event->accept();
    return;
  }
  QWidget::mousePressEvent(event);
}

void SketchCanvas::mouseMoveEvent(QMouseEvent* event) {
  const QPointF pos = event->position();
  if (drag_mode_ == DragMode::Pan) {
    offset_ += (pos - last_widget_);
    last_widget_ = pos;
    fitted_ = false;
    update();
    return;
  }
  if (drag_mode_ == DragMode::MovePoint) {
    const QPointF img_pos = widget_to_image(pos);
    emit landmarkPlaced(drag_lm_, img_pos.x(), img_pos.y());
    update();
    return;
  }
  if (drag_mode_ == DragMode::SpanLeft || drag_mode_ == DragMode::SpanRight) {
    if (model_) {
      const SketchMark& m = model_->mark(drag_lm_);
      if (m.has_span()) {
        const double ix = widget_to_image(pos).x();
        const double lx = drag_mode_ == DragMode::SpanLeft ? ix : *m.span_left_x;
        const double rx = drag_mode_ == DragMode::SpanRight ? ix : *m.span_right_x;
        emit bandSpanEdited(drag_lm_, lx, rx);
      }
    }
    update();
    return;
  }
  if (drag_mode_ == DragMode::SpanCreate && sketch_landmark_supports_span(drag_lm_)) {
    if (std::abs(pos.x() - press_widget_.x()) >= kSpanDragThresholdPx) {
      drag_preview_end_ = QPointF(widget_to_image(pos).x(), press_img_.y());
      update();
    }
    return;
  }
  QWidget::mouseMoveEvent(event);
}

void SketchCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (drag_mode_ == DragMode::SpanCreate && event->button() == Qt::LeftButton) {
    const QPointF pos = event->position();
    const double dx_widget = std::abs(pos.x() - press_widget_.x());
    if (sketch_landmark_supports_span(drag_lm_) && dx_widget >= kSpanDragThresholdPx) {
      const double end_x = widget_to_image(pos).x();
      const double cx = 0.5 * (press_img_.x() + end_x);
      emit bandPlacedWithSpan(drag_lm_, cx, press_img_.y(), press_img_.x(), end_x);
    } else {
      emit landmarkPlaced(drag_lm_, press_img_.x(), press_img_.y());
    }
  }
  drag_mode_ = DragMode::None;
  drag_preview_end_.reset();
  update();
  QWidget::mouseReleaseEvent(event);
}

void SketchCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && !image_.isNull()) {
    fit_to_view();
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

void SketchCanvas::wheelEvent(QWheelEvent* event) {
  if (image_.isNull()) return;
  const double delta = event->angleDelta().y();
  if (std::abs(delta) < 1e-3) return;
  const double factor = delta > 0 ? 1.15 : (1.0 / 1.15);
  zoom_about(zoom_ * factor, event->position());
  event->accept();
}

void SketchCanvas::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasUrls()) {
    for (const QUrl& u : event->mimeData()->urls()) {
      if (u.isLocalFile()) {
        event->acceptProposedAction();
        return;
      }
    }
  }
}

void SketchCanvas::dropEvent(QDropEvent* event) {
  for (const QUrl& u : event->mimeData()->urls()) {
    if (u.isLocalFile()) {
      emit fileDropped(u.toLocalFile());
      event->acceptProposedAction();
      return;
    }
  }
}

void SketchCanvas::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.fillRect(rect(), QColor(0x16, 0x18, 0x1e));

  if (image_.isNull()) {
    p.setPen(QColor(0xb8, 0xbf, 0xcc));
    p.setFont(ui::theme_font(this, QStringLiteral("fs_body")));
    p.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap,
               QStringLiteral("No sketch loaded.\n\nClick \"Open sketch...\" or drop a local "
                              "PNG/JPG here, choose a character card, then click to place each "
                              "landmark manually.\n(Drag horizontally on Bust, Waist, or Hip to "
                              "measure width.)"));
    return;
  }

  const QRectF dest(offset_.x(), offset_.y(), image_.width() * zoom_, image_.height() * zoom_);
  p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 2.0);
  p.drawImage(dest, image_);
  p.setPen(QPen(QColor(0x45, 0x4b, 0x59), 1.0));
  p.drawRect(dest);

  if (model_) {
    const SketchMark& crown = model_->mark(SketchLandmark::Crown);
    const SketchMark& heel = model_->mark(SketchLandmark::Heel);
    if (ruler_guide_ && crown.placed && heel.placed && heel.y > crown.y) {
      paint_ruler(p, crown, heel);
    }
    paint_landmarks(p);
  }

  if (drag_mode_ == DragMode::SpanCreate && drag_preview_end_) {
    const QPointF a = image_to_widget(press_img_);
    const QPointF b = image_to_widget(*drag_preview_end_);
    p.setPen(QPen(QColor(0xf7, 0xdc, 0x6f), 2.0, Qt::DashLine));
    p.drawLine(a, b);
    p.drawEllipse(a, 4.0, 4.0);
    p.drawEllipse(b, 4.0, 4.0);
  }
}

void SketchCanvas::paint_ruler(QPainter& p, const SketchMark& crown, const SketchMark& heel) const {
  const QPointF w_crown = image_to_widget(QPointF(crown.x, crown.y));
  const QPointF w_heel = image_to_widget(QPointF(heel.x, heel.y));
  const double top_y = w_crown.y();
  const double bot_y = w_heel.y();
  const double h_px = bot_y - top_y;
  if (h_px < 20.0) return;

  p.save();
  // Vertical plumb line from Crown.
  p.setPen(QPen(QColor(0x5d, 0xad, 0xe2, 110), 1.0, Qt::DashLine));
  p.drawLine(QPointF(w_crown.x(), top_y - 10.0), QPointF(w_crown.x(), bot_y + 10.0));

  // Ruler bar placed cleanly inside the left side of the canvas/figure frame.
  const double bar_x = std::clamp(offset_.x() + 28.0, 26.0, std::max(26.0, width() * 0.22));
  p.setPen(QPen(QColor(0xd5, 0xdb, 0xe5, 190), 1.5));
  p.drawLine(QPointF(bar_x, top_y), QPointF(bar_x, bot_y));

  p.setFont(ui::theme_font(this, QStringLiteral("fs_micro")));
  // 10%H ticks from 0% (Heel) to 100% (Crown).
  for (int pct = 0; pct <= 100; pct += 10) {
    const double y = bot_y - (pct / 100.0) * h_px;
    const bool major = (pct == 0 || pct == 50 || pct == 100);
    p.setPen(QPen(QColor(0xd5, 0xdb, 0xe5, major ? 220 : 140), major ? 1.5 : 1.0));
    p.drawLine(QPointF(bar_x - (major ? 7.0 : 4.0), y), QPointF(bar_x + 4.0, y));
    if (pct % 20 == 0) {
      p.drawText(QRectF(bar_x - 36.0, y - 8.0, 28.0, 16.0), Qt::AlignRight | Qt::AlignVCenter,
                 QStringLiteral("%1%").arg(pct));
    }
  }

  // Head-unit guide ticks on the right of the ruler bar (target heads if known, else 7.5).
  const double heads = targets_.head_heights.value_or(7.5);
  if (heads >= 4.0 && heads <= 10.0) {
    p.setPen(QPen(QColor(0x58, 0xd6, 0x8d, 150), 1.0, Qt::DotLine));
    const int whole = static_cast<int>(std::floor(heads));
    for (int i = 1; i <= whole; ++i) {
      const double y = top_y + (static_cast<double>(i) / heads) * h_px;
      p.drawLine(QPointF(bar_x, y), QPointF(bar_x + 12.0, y));
      p.drawText(QPointF(bar_x + 14.0, y + 4.0), QStringLiteral("%1h").arg(i));
    }
  }

  // Target %H station ticks offset cleanly to the right of head-unit labels.
  auto target_tick = [&](std::optional<double> pct_h, const QString& tag) {
    if (!pct_h) return;
    const double y = bot_y - (*pct_h / 100.0) * h_px;
    p.setPen(QPen(QColor(0xf5, 0xb0, 0x41, 180), 1.3, Qt::DashLine));
    p.drawLine(QPointF(bar_x + 32.0, y), QPointF(bar_x + 42.0, y));
    p.drawText(QPointF(bar_x + 44.0, y + 4.0), tag);
  };
  target_tick(targets_.bust_pct, QStringLiteral("T:Bust"));
  target_tick(targets_.waist_pct, QStringLiteral("T:Waist"));
  target_tick(targets_.hip_pct, QStringLiteral("T:Hip"));
  target_tick(targets_.crotch_pct, QStringLiteral("T:Crotch"));

  p.restore();
}

void SketchCanvas::paint_landmarks(QPainter& p) const {
  if (!model_) return;
  p.save();
  p.setFont(ui::theme_font(this, QStringLiteral("fs_micro")));

  const SketchMark& ls = model_->mark(SketchLandmark::LeftShoulder);
  const SketchMark& rs = model_->mark(SketchLandmark::RightShoulder);
  if (ls.placed && rs.placed) {
    p.setPen(QPen(landmark_color(SketchLandmark::LeftShoulder), 1.8));
    p.drawLine(image_to_widget(QPointF(ls.x, ls.y)), image_to_widget(QPointF(rs.x, rs.y)));
  }

  const double guide_x0 = std::max(8.0, offset_.x() - 12.0);
  const double guide_x1 = std::min(width() - 8.0, offset_.x() + image_.width() * zoom_ + 12.0);

  for (SketchLandmark lm : kSketchLandmarks) {
    const SketchMark& m = model_->mark(lm);
    if (!m.placed) continue;
    const QColor col = landmark_color(lm);
    const QPointF wp = image_to_widget(QPointF(m.x, m.y));
    const bool is_active = (lm == active_);

    // Horizontal reference hairline across the figure for reading alignment.
    QColor hair = col;
    hair.setAlpha(is_active ? 140 : 75);
    p.setPen(QPen(hair, 1.0, Qt::DashLine));
    p.drawLine(QPointF(guide_x0, wp.y()), QPointF(guide_x1, wp.y()));

    // Span bracket for Bust / Waist / Hip if user dragged/placed a width span.
    if (m.has_span()) {
      const QPointF wl = image_to_widget(QPointF(*m.span_left_x, m.y));
      const QPointF wr = image_to_widget(QPointF(*m.span_right_x, m.y));
      p.setPen(QPen(col, 2.2));
      p.drawLine(wl, wr);
      p.drawLine(QPointF(wl.x(), wl.y() - 6.0), QPointF(wl.x(), wl.y() + 6.0));
      p.drawLine(QPointF(wr.x(), wr.y() - 6.0), QPointF(wr.x(), wr.y() + 6.0));
    }

    // Point marker.
    p.setPen(QPen(QColor(0x10, 0x12, 0x16), 2.0));
    p.setBrush(col);
    const double rad = is_active ? 6.5 : 5.0;
    p.drawEllipse(wp, rad, rad);

    // Label pill next to the point (L Shoulder sits to the left so it never covers the chest).
    const QString tag = QString::fromLatin1(sketch_landmark_label(lm));
    const QFontMetrics fm(p.font());
    const int tw = fm.horizontalAdvance(tag) + 8;
    const int th = fm.height() + 2;
    const double pill_x =
        (lm == SketchLandmark::LeftShoulder) ? (wp.x() - tw - 9.0) : (wp.x() + 9.0);
    const QRectF pill(pill_x, wp.y() - 0.5 * th, tw, th);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x12, 0x14, 0x1a, 205));
    p.drawRoundedRect(pill, 3.0, 3.0);
    p.setPen(col);
    p.drawText(pill, Qt::AlignCenter, tag);
  }
  p.restore();
}

// ---- SketchCheckPanel ----------------------------------------------------------------------

SketchCheckPanel::SketchCheckPanel(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureLabSketchCheckPanel"));
  auto* outer = new QVBoxLayout(this);
  ui::theme_gaps(this, outer, "space_xs", {"0"});

  auto* split = new QSplitter(Qt::Horizontal, this);
  outer->addWidget(split, 1);

  // Left: toolbar + interactive sketch canvas.
  auto* left = new QWidget(split);
  auto* ll = new QVBoxLayout(left);
  ui::theme_gaps(left, ll, "space_xs", {"0"});

  auto* bar1 = new QHBoxLayout();
  ui::theme_gaps(left, bar1, "space_xs");
  bar1->addWidget(new QLabel(QStringLiteral("Card"), left));
  card_combo_ = new QComboBox(left);
  card_combo_->setObjectName(QStringLiteral("figureLabSketchCard"));
  card_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  card_combo_->setMinimumContentsLength(10);
  bar1->addWidget(card_combo_, 1);
  open_btn_ = new QPushButton(QStringLiteral("Open sketch..."), left);
  open_btn_->setObjectName(QStringLiteral("figureLabSketchOpen"));
  bar1->addWidget(open_btn_);
  fit_btn_ = new QPushButton(QStringLiteral("Fit"), left);
  fit_btn_->setObjectName(QStringLiteral("figureLabSketchFit"));
  bar1->addWidget(fit_btn_);
  ruler_box_ = new QCheckBox(QStringLiteral("Ruler guide"), left);
  ruler_box_->setObjectName(QStringLiteral("figureLabSketchRuler"));
  ruler_box_->setChecked(true);
  bar1->addWidget(ruler_box_);
  ll->addLayout(bar1);

  auto* bar2 = new QHBoxLayout();
  ui::theme_gaps(left, bar2, "space_xs");
  auto_advance_box_ = new QCheckBox(QStringLiteral("Auto-next"), left);
  auto_advance_box_->setObjectName(QStringLiteral("figureLabSketchAutoAdvance"));
  auto_advance_box_->setChecked(true);
  bar2->addWidget(auto_advance_box_);
  active_label_ = new QLabel(left);
  active_label_->setObjectName(QStringLiteral("figureLabSketchActive"));
  bar2->addWidget(active_label_, 1);
  undo_btn_ = new QPushButton(QStringLiteral("Undo"), left);
  undo_btn_->setObjectName(QStringLiteral("figureLabSketchUndo"));
  bar2->addWidget(undo_btn_);
  clear_btn_ = new QPushButton(QStringLiteral("Clear"), left);
  clear_btn_->setObjectName(QStringLiteral("figureLabSketchClear"));
  bar2->addWidget(clear_btn_);
  ll->addLayout(bar2);

  canvas_ = new SketchCanvas(left);
  canvas_->set_model(&model_);
  ll->addWidget(canvas_, 1);

  sketch_info_ = new QLabel(QStringLiteral("No sketch image loaded. Human-first: zero "
                                           "auto-detection, zero auto-correction."),
                            left);
  sketch_info_->setObjectName(QStringLiteral("figureLabSketchInfo"));
  sketch_info_->setWordWrap(true);
  ll->addWidget(sketch_info_);

  // Right: card targets, landmark buttons, and delta readout table inside a scroll area.
  auto* scroll = new QScrollArea(split);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setMinimumWidth(330);

  auto* right = new QWidget(scroll);
  right->setObjectName(QStringLiteral("figureLabSketchSidebar"));
  auto* rl = new QVBoxLayout(right);
  ui::theme_gaps(right, rl, "space_xs", {"0", "0", "0", "0"});

  auto* card_box = new QGroupBox(QStringLiteral("Character Card Targets"), right);
  auto* cbl = new QVBoxLayout(card_box);
  ui::theme_gaps(card_box, cbl, "space_xs");
  card_summary_ = new QLabel(QStringLiteral("Pick a character card to compare ratios."), card_box);
  card_summary_->setObjectName(QStringLiteral("figureLabSketchCardSummary"));
  card_summary_->setWordWrap(true);
  cbl->addWidget(card_summary_);
  rl->addWidget(card_box);

  auto* lm_box = new QGroupBox(QStringLiteral("Manual Landmarks (click to arm)"), right);
  auto* lml = new QVBoxLayout(lm_box);
  ui::theme_gaps(lm_box, lml, "space_xs");
  auto* grid = new QGridLayout();
  ui::theme_grid_gaps(lm_box, grid, "space_xs", "space_xs");
  for (std::size_t i = 0; i < kSketchLandmarkCount; ++i) {
    const SketchLandmark lm = kSketchLandmarks[i];
    auto* btn = new QPushButton(lm_box);
    btn->setObjectName(QStringLiteral("figureLabSketchLm_") +
                       QString::fromLatin1(sketch_landmark_id(lm)));
    btn->setCheckable(true);
    lm_buttons_[i] = btn;
    grid->addWidget(btn, static_cast<int>(i / 2), static_cast<int>(i % 2));
    connect(btn, &QPushButton::clicked, this, [this, lm]() { set_active_landmark(lm); });
  }
  lml->addLayout(grid);
  remove_btn_ = new QPushButton(QStringLiteral("Clear selected landmark"), lm_box);
  remove_btn_->setObjectName(QStringLiteral("figureLabSketchRemoveSelected"));
  connect(remove_btn_, &QPushButton::clicked, this, [this]() { clear_landmark(active_); });
  lml->addWidget(remove_btn_);
  rl->addWidget(lm_box);

  auto* out_box = new QGroupBox(QStringLiteral("Measured Ratios && Signed %H Deltas"), right);
  auto* ol = new QVBoxLayout(out_box);
  ui::theme_gaps(out_box, ol, "space_xs");
  readout_summary_ = new QLabel(out_box);
  readout_summary_->setObjectName(QStringLiteral("figureLabSketchSummary"));
  readout_summary_->setWordWrap(true);
  ol->addWidget(readout_summary_);

  table_ = new QTableWidget(0, 4, out_box);
  table_->setObjectName(QStringLiteral("figureLabSketchTable"));
  table_->setHorizontalHeaderLabels({QStringLiteral("Metric"), QStringLiteral("Measured"),
                                     QStringLiteral("Target"), QStringLiteral("Delta")});
  table_->verticalHeader()->setVisible(false);
  table_->verticalHeader()->setDefaultSectionSize(22);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  table_->setMinimumHeight(250);
  ol->addWidget(table_, 1);
  rl->addWidget(out_box, 1);

  scroll->setWidget(right);
  split->setStretchFactor(0, 3);
  split->setStretchFactor(1, 2);
  split->setSizes({560, 430});

  connect(open_btn_, &QPushButton::clicked, this, &SketchCheckPanel::open_sketch_dialog);
  connect(fit_btn_, &QPushButton::clicked, canvas_, &SketchCanvas::fit_to_view);
  connect(ruler_box_, &QCheckBox::toggled, this, &SketchCheckPanel::set_ruler_guide);
  connect(auto_advance_box_, &QCheckBox::toggled, this, &SketchCheckPanel::set_auto_advance);
  connect(undo_btn_, &QPushButton::clicked, this, &SketchCheckPanel::undo_landmark);
  connect(clear_btn_, &QPushButton::clicked, this, &SketchCheckPanel::clear_all_landmarks);
  connect(card_combo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (syncing_card_) return;
    current_index_ = (index >= 0 && index < subjects_.size()) ? index : -1;
    refresh_ui();
    if (const Subject* s = selected_subject()) emit cardSelected(s->id);
  });

  connect(canvas_, &SketchCanvas::landmarkPlaced, this,
          [this](SketchLandmark lm, double x, double y) { place_landmark(lm, x, y); });
  connect(canvas_, &SketchCanvas::bandPlacedWithSpan, this,
          [this](SketchLandmark lm, double cx, double y, double lx, double rx) {
            place_band_with_span(lm, cx, y, lx, rx);
          });
  connect(canvas_, &SketchCanvas::bandSpanEdited, this,
          [this](SketchLandmark lm, double lx, double rx) { set_band_span(lm, lx, rx); });
  connect(canvas_, &SketchCanvas::landmarkCleared, this,
          [this](SketchLandmark lm) { clear_landmark(lm); });
  connect(canvas_, &SketchCanvas::fileDropped, this,
          [this](const QString& path) { load_sketch_file(path); });

  refresh_ui();
}

void SketchCheckPanel::set_subjects(const QVector<Subject>& subjects) {
  const QString keep_id = selected_card_id();
  subjects_ = subjects;
  syncing_card_ = true;
  {
    const QSignalBlocker b(card_combo_);
    card_combo_->clear();
    for (const Subject& s : subjects_) {
      card_combo_->addItem(QStringLiteral("%1 (%2)").arg(s.name, s.id), s.id);
    }
  }
  current_index_ = -1;
  syncing_card_ = false;
  if (!keep_id.isEmpty()) {
    select_card(keep_id);
  } else if (!subjects_.isEmpty()) {
    current_index_ = 0;
    const QSignalBlocker b(card_combo_);
    card_combo_->setCurrentIndex(0);
  }
  refresh_ui();
}

bool SketchCheckPanel::select_card(const QString& id) {
  for (int i = 0; i < subjects_.size(); ++i) {
    if (subjects_[i].id == id) {
      current_index_ = i;
      syncing_card_ = true;
      const QSignalBlocker b(card_combo_);
      card_combo_->setCurrentIndex(i);
      syncing_card_ = false;
      refresh_ui();
      return true;
    }
  }
  return false;
}

QString SketchCheckPanel::selected_card_id() const {
  const Subject* s = selected_subject();
  return s ? s->id : QString();
}

const Subject* SketchCheckPanel::selected_subject() const {
  return (current_index_ >= 0 && current_index_ < subjects_.size()) ? &subjects_[current_index_]
                                                                    : nullptr;
}

void SketchCheckPanel::open_sketch_dialog() {
  const QString path = QFileDialog::getOpenFileName(
      this, QStringLiteral("Open sketch image"), QString(),
      QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
  if (!path.isEmpty()) load_sketch_file(path);
}

bool SketchCheckPanel::load_sketch_file(const QString& path) {
  const QImage img(path);
  if (img.isNull()) {
    emit statusMessage(QStringLiteral("Could not load sketch image: %1").arg(path));
    return false;
  }
  set_sketch_image(img, QFileInfo(path).fileName());
  return true;
}

void SketchCheckPanel::set_sketch_image(const QImage& image, const QString& label) {
  sketch_label_ = label.isEmpty() ? QStringLiteral("local sketch") : label;
  canvas_->set_image(image);
  if (image.isNull()) {
    sketch_info_->setText(QStringLiteral("No sketch image loaded."));
  } else {
    sketch_info_->setText(QStringLiteral("Sketch: %1 (%2 x %3 px) — manual landmarks only; "
                                         "zero auto-detection or auto-warp.")
                              .arg(sketch_label_)
                              .arg(image.width())
                              .arg(image.height()));
  }
  refresh_ui();
}

void SketchCheckPanel::set_active_landmark(SketchLandmark lm) {
  active_ = lm;
  canvas_->set_active_landmark(lm);
  refresh_ui();
}

void SketchCheckPanel::advance_if_enabled() {
  if (!auto_advance_) return;
  if (const auto next = model_.next_unplaced()) {
    active_ = *next;
    canvas_->set_active_landmark(active_);
  }
}

void SketchCheckPanel::place_landmark(SketchLandmark lm, double x, double y) {
  model_.place_landmark(lm, x, y);
  active_ = lm;
  advance_if_enabled();
  refresh_ui();
  emit landmarksUpdated();
}

void SketchCheckPanel::place_band_with_span(SketchLandmark lm, double center_x, double y,
                                            double left_x, double right_x) {
  model_.place_band_with_span(lm, center_x, y, left_x, right_x);
  active_ = lm;
  advance_if_enabled();
  refresh_ui();
  emit landmarksUpdated();
}

void SketchCheckPanel::set_band_span(SketchLandmark lm, double left_x, double right_x) {
  model_.set_band_span(lm, left_x, right_x);
  active_ = lm;
  refresh_ui();
  emit landmarksUpdated();
}

void SketchCheckPanel::clear_landmark(SketchLandmark lm) {
  model_.clear_landmark(lm);
  active_ = lm;
  canvas_->set_active_landmark(active_);
  refresh_ui();
  emit landmarksUpdated();
}

void SketchCheckPanel::clear_all_landmarks() {
  model_.clear_all();
  active_ = SketchLandmark::Crown;
  canvas_->set_active_landmark(active_);
  refresh_ui();
  emit landmarksUpdated();
}

bool SketchCheckPanel::undo_landmark() {
  if (!model_.undo()) return false;
  if (const auto next = model_.next_unplaced()) active_ = *next;
  canvas_->set_active_landmark(active_);
  refresh_ui();
  emit landmarksUpdated();
  return true;
}

void SketchCheckPanel::set_ruler_guide(bool on) {
  if (ruler_box_->isChecked() != on) {
    const QSignalBlocker b(ruler_box_);
    ruler_box_->setChecked(on);
  }
  canvas_->set_ruler_guide(on);
}

bool SketchCheckPanel::ruler_guide() const { return canvas_->ruler_guide(); }

void SketchCheckPanel::set_auto_advance(bool on) {
  auto_advance_ = on;
  if (auto_advance_box_->isChecked() != on) {
    const QSignalBlocker b(auto_advance_box_);
    auto_advance_box_->setChecked(on);
  }
}

bool SketchCheckPanel::auto_advance() const { return auto_advance_; }

SketchProportionReport SketchCheckPanel::report() const {
  const Subject* s = selected_subject();
  return model_.evaluate(s ? s->targets : CardTargets{}, s ? s->head_heights : std::nullopt);
}

void SketchCheckPanel::refresh_ui() {
  const Subject* s = selected_subject();
  const CardTargets card = s ? s->targets : CardTargets{};
  const std::optional<double> hh = s ? s->head_heights : std::nullopt;
  const CardProportionTargets targets = card_proportion_targets(card, hh);
  canvas_->set_targets(targets);
  canvas_->update();

  if (s) {
    QString head_info = QString::fromStdString(targets.head_source);
    card_summary_->setText(QStringLiteral("%1 (%2) | height %3 | %4 | %5")
                               .arg(s->name, s->id, height_text(card), grades_text(card),
                                    head_info));
  } else {
    card_summary_->setText(QStringLiteral("No character card selected — showing measured ratios "
                                          "only."));
  }

  const QString active_name = QString::fromLatin1(sketch_landmark_label(active_));
  active_label_->setText(sketch_landmark_supports_span(active_)
                             ? QStringLiteral("Next: %1 (click or drag L-R)").arg(active_name)
                             : QStringLiteral("Next: %1").arg(active_name));

  for (std::size_t i = 0; i < kSketchLandmarkCount; ++i) {
    const SketchLandmark lm = kSketchLandmarks[i];
    const SketchMark& m = model_.mark(lm);
    QPushButton* btn = lm_buttons_[i];
    const QSignalBlocker b(btn);
    btn->setChecked(lm == active_);
    btn->setText(QStringLiteral("%1 %2")
                     .arg(m.placed ? QStringLiteral("[x]") : QStringLiteral("[ ]"),
                          QString::fromLatin1(sketch_landmark_label(lm))));
  }

  undo_btn_->setEnabled(model_.can_undo());
  clear_btn_->setEnabled(model_.placed_count() > 0);
  remove_btn_->setEnabled(model_.mark(active_).placed);

  const SketchProportionReport r = model_.evaluate(card, hh);
  QString sum_text = QString::fromStdString(r.summary);
  if (r.shoulder_tilt_deg) {
    sum_text += QStringLiteral(" | shoulder tilt %1°")
                    .arg(*r.shoulder_tilt_deg, 0, 'f', 1);
  }
  readout_summary_->setText(sum_text);

  table_->setRowCount(static_cast<int>(r.rows.size()));
  for (int row = 0; row < static_cast<int>(r.rows.size()); ++row) {
    const ProportionDeltaRow& d = r.rows[static_cast<std::size_t>(row)];
    auto make_item = [&](const QString& text, const QString& tip) {
      auto* item = new QTableWidgetItem(text);
      if (!tip.isEmpty()) item->setToolTip(tip);
      return item;
    };
    const QString tip = QString::fromStdString(
        d.target_note.empty() ? d.status_note : d.target_note);
    table_->setItem(row, 0, make_item(QString::fromStdString(d.label), tip));
    table_->setItem(row, 1, make_item(format_measured_cell(d), tip));
    table_->setItem(row, 2, make_item(format_target_cell(d), tip));
    auto* delta_item = make_item(format_delta_cell(d), tip);
    if (d.delta) {
      const double abs_d = d.unit == "%H" ? std::abs(*d.delta) : std::abs(*d.delta) * 50.0;
      if (abs_d <= 1.5) {
        delta_item->setBackground(QColor(0x2a, 0x5a, 0x32, 95));
      } else if (abs_d <= 3.5) {
        delta_item->setBackground(QColor(0x6a, 0x52, 0x18, 95));
      } else {
        delta_item->setBackground(QColor(0x6a, 0x28, 0x28, 95));
      }
    }
    table_->setItem(row, 3, delta_item);
  }
}

}  // namespace rp::dashboard::figure_lab
