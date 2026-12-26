// FigureCanvas2D: mouse, wheel, keys and the context menu.

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"

namespace rp::dashboard::figure_lab {

namespace {
constexpr double kHandleHit = 8.0;  // widget px
constexpr double kLineHit = 6.0;
constexpr double kMinFrame = 4.0;  // image px between crown and floor
}  // namespace

FigureCanvas2D::Hit FigureCanvas2D::hitTest(QPointF pos) const {
  Hit best;
  if (source_.isNull() || !overlay_) return best;
  const ImageFrame& f = landmarks_.frame;

  // Edge handles first: they sit on the band lines.
  double best_d = kHandleHit;
  for (Band b : kBands) {
    const double row = band_row(f, landmarks_.bands[static_cast<int>(b)]);
    for (const bool left : {true, false}) {
      const QPointF c = imageToWidget({displayedEdge(b, left), row});
      const double d = std::max(std::abs(c.x() - pos.x()), std::abs(c.y() - pos.y()));
      if (d <= best_d) {
        best_d = d;
        best = Hit{left ? Drag::EdgeLeft : Drag::EdgeRight, b};
      }
    }
  }
  if (best.drag != Drag::None) return best;

  // The centre line, between crown and floor.
  {
    const QPointF top = imageToWidget({f.centre_x, f.crown_y});
    const QPointF bottom = imageToWidget({f.centre_x, f.floor_y});
    if (std::abs(pos.x() - top.x()) <= kLineHit && pos.y() >= top.y() - kLineHit &&
        pos.y() <= bottom.y() + kLineHit) {
      return Hit{Drag::Centre, Band::Waist};
    }
  }

  // Horizontal lines: the nearest one within reach.
  best_d = kLineHit;
  const auto consider = [&](double row, Hit hit) {
    const double d = std::abs(imageToWidget({0, row}).y() - pos.y());
    if (d <= best_d) {
      best_d = d;
      best = hit;
    }
  };
  consider(f.crown_y, Hit{Drag::Crown, Band::Waist});
  consider(f.floor_y, Hit{Drag::Floor, Band::Waist});
  if (art_tools_) {
    for (const auto guide : kGuides)
      consider(guides_.row(guide, f), Hit{Drag::GuideRow, Band::Waist, guide});
  }
  for (Band b : kBands) consider(band_row(f, landmarks_.bands[static_cast<int>(b)]), Hit{Drag::Band, b});
  return best;
}

void FigureCanvas2D::dragTo(QPointF pos) {
  const QPointF ip = widgetToImage(pos);
  ImageFrame& f = landmarks_.frame;
  const double w = source_.width();
  const double h = source_.height();
  bool warp = true;
  switch (drag_.drag) {
    case Drag::GuideRow:
      if (guides_.place(drag_.guide, ip.y(), f)) {
        update();
        emit measurementsChanged();
      }
      return;
    case Drag::Crown:
      f.crown_y = dragged_crown_row(ip.y(), f.floor_y, h, kMinFrame);
      landmarks_.mark_placed(kPlacedCrown);
      break;
    case Drag::Floor:
      f.floor_y = dragged_floor_row(ip.y(), f.crown_y, h, kMinFrame);
      landmarks_.mark_placed(kPlacedFloor);
      break;
    case Drag::Centre:
      f.centre_x = std::clamp(ip.x(), 0.0, w);
      landmarks_.mark_placed(kPlacedCentre);
      break;
    case Drag::Band:
      set_band_row(landmarks_, drag_.band, ip.y());
      landmarks_.mark_placed(band_name(drag_.band));
      syncUnplacedBands();
      break;
    case Drag::EdgeLeft:
    case Drag::EdgeRight: {
      EdgeHandles& e = edges_[static_cast<int>(drag_.band)];
      (drag_.drag == Drag::EdgeLeft ? e.left : e.right) = std::clamp(ip.x(), 0.0, w);
      e.from_alpha = false;  // a hand-placed edge is no longer the alpha envelope
      e.alpha_spans = 0;
      warp = false;
      break;
    }
    case Drag::None:
    case Drag::Pan:
      return;
  }
  recompute();
  if (warp) requestWarp();
  update();
  emit landmarksChanged();
  emit measurementsChanged();
}

void FigureCanvas2D::mousePressEvent(QMouseEvent* event) {
  const QPointF pos = event->position();
  drag_last_ = pos;
  if (event->button() == Qt::MiddleButton) {
    drag_ = Hit{Drag::Pan, Band::Waist};
  } else if (event->button() == Qt::LeftButton) {
    drag_ = hitTest(pos);
    if (drag_.drag == Drag::None) drag_.drag = Drag::Pan;
  } else {
    QWidget::mousePressEvent(event);
    return;
  }
  setCursor(drag_.drag == Drag::Pan ? Qt::ClosedHandCursor : cursor().shape());
  event->accept();
}

void FigureCanvas2D::mouseMoveEvent(QMouseEvent* event) {
  const QPointF pos = event->position();
  if (drag_.drag == Drag::None) {
    switch (hitTest(pos).drag) {
      case Drag::GuideRow:
      case Drag::Crown:
      case Drag::Floor:
      case Drag::Band: setCursor(Qt::SizeVerCursor); break;
      case Drag::Centre:
      case Drag::EdgeLeft:
      case Drag::EdgeRight: setCursor(Qt::SizeHorCursor); break;
      default: setCursor(Qt::ArrowCursor); break;
    }
    return;
  }
  if (drag_.drag == Drag::Pan) {
    offset_ += pos - drag_last_;
    drag_last_ = pos;
    fitted_ = false;
    update();
    return;
  }
  dragTo(pos);
}

void FigureCanvas2D::mouseReleaseEvent(QMouseEvent* event) {
  if (drag_.drag == Drag::GuideRow) emit guidesEdited();
  const bool was_landmark = drag_.drag != Drag::None && drag_.drag != Drag::Pan;
  drag_ = Hit{};
  setCursor(Qt::ArrowCursor);
  if (was_landmark) requestWarp();  // full quality follows once idle
  event->accept();
}

void FigureCanvas2D::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) fitToView();
}

void FigureCanvas2D::wheelEvent(QWheelEvent* event) {
  const double steps = event->angleDelta().y();
  if (steps == 0) return;
  zoomAbout(zoom_ * std::pow(1.0015, steps), event->position());
  event->accept();
}

void FigureCanvas2D::keyPressEvent(QKeyEvent* event) {
  switch (event->key()) {
    case Qt::Key_F: fitToView(); break;
    case Qt::Key_O: setOverlay(!overlay_); break;
    case Qt::Key_G: setGhost(!ghost_, ghost_opacity_); break;
    case Qt::Key_A: autoFitAllEdges(); break;
    default: QWidget::keyPressEvent(event); return;
  }
  event->accept();
}

void FigureCanvas2D::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if (fitted_) fitToView();
}

void FigureCanvas2D::contextMenuEvent(QContextMenuEvent* event) {
  QMenu menu(this);
  QAction* fit_all = menu.addAction(QStringLiteral("Auto-fit edges from alpha (A)"));
  fit_all->setEnabled(has_alpha_);
  if (!has_alpha_) fit_all->setToolTip(QStringLiteral("The image has no transparent pixels"));
  QAction* clear = menu.addAction(QStringLiteral("Clear edge handles"));
  QAction* reset = menu.addAction(QStringLiteral("Reset landmarks to defaults"));
  menu.addSeparator();
  QAction* overlay = menu.addAction(QStringLiteral("Overlay (O)"));
  overlay->setCheckable(true);
  overlay->setChecked(overlay_);
  QAction* ghost = menu.addAction(QStringLiteral("Ghost of the original (G)"));
  ghost->setCheckable(true);
  ghost->setChecked(ghost_);
  QAction* fit = menu.addAction(QStringLiteral("Fit view (F)"));
  QAction* chosen = menu.exec(event->globalPos());
  if (chosen == fit_all) autoFitAllEdges();
  else if (chosen == clear) clearBandEdges();
  else if (chosen == reset) resetLandmarks();
  else if (chosen == overlay) setOverlay(!overlay_);
  else if (chosen == ghost) setGhost(!ghost_, ghost_opacity_);
  else if (chosen == fit) fitToView();
}

}  // namespace rp::dashboard::figure_lab
