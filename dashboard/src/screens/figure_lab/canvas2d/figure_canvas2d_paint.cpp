// FigureCanvas2D: painting (image, ghost, warp preview, landmark overlay, readout).

#include <QFontMetrics>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <algorithm>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"

namespace rp::dashboard::figure_lab {

namespace {

const QColor kBackground(28, 29, 33);
const QColor kFrameColour(235, 235, 235);
const QColor kCentreColour(90, 220, 230);
const QColor kPanel(16, 17, 20, 205);
const QColor kText(230, 230, 230);
const QColor kMuted(170, 170, 175);

QColor band_colour(Band b) {
  switch (b) {
    case Band::Bust: return {255, 125, 165};
    case Band::Waist: return {255, 200, 80};
    case Band::Hips: return {120, 195, 255};
  }
  return kText;
}

QPen line_pen(const QColor& colour, bool placed, double width = 1.5) {
  QPen pen(colour, width);
  pen.setCosmetic(true);
  if (!placed) pen.setDashPattern({5.0, 4.0});
  return pen;
}

// Text with a dark halo so it reads over any art.
void halo_text(QPainter& p, QPointF at, const QString& text, const QColor& colour) {
  QPainterPath path;
  path.addText(at, p.font(), text);
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.strokePath(path, QPen(QColor(0, 0, 0, 200), 3.0));
  p.fillPath(path, colour);
  p.restore();
}

QString short_label(const BandReading& r, bool side) {
  QString s = QString::fromLatin1(band_name(r.band));
  if (!r.has_reading) {
    s += QStringLiteral("  no reading");
  } else {
    s += side ? QStringLiteral("  depth ") : QStringLiteral("  width ");
    s += QStringLiteral("%1 px").arg(reading_units(r), 0, 'f', 0);
    if (const auto cm = reading_cm(r)) s += QStringLiteral(" = %1 cm").arg(*cm, 0, 'f', 1);
    s += QStringLiteral("  ") + QString::fromLatin1(confidence_name(r.measurement.confidence));
  }
  s += QStringLiteral("  target: ") + QString::fromStdString(r.target);
  return s;
}

}  // namespace

void FigureCanvas2D::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), kBackground);
  if (source_.isNull()) {
    p.setPen(kMuted);
    p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No concept image"));
    return;
  }
  paintImage(p);
  if (art_tools_) paintSilhouette(p);
  if (overlay_) {
    if (art_tools_) paintArtGuides(p);
    paintOverlay(p);
    if (!art_tools_) paintReadout(p);
  }
}

void FigureCanvas2D::paintImage(QPainter& p) const {
  p.save();
  p.translate(offset_);
  p.scale(zoom_, zoom_);
  p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 2.0);
  const QRectF target(0, 0, source_.width(), source_.height());
  if (!preview_.isNull()) {
    if (ghost_ && ghost_opacity_ > 0.0) {
      p.setOpacity(art_tools_ && !has_alpha_ ? 1.0 : ghost_opacity_);
      p.drawImage(target, source_);
      p.setOpacity(1.0);
    }
    // Opaque concept sheets would completely cover a ghost painted underneath.
    if (art_tools_ && ghost_ && !has_alpha_) p.setOpacity(1.0 - ghost_opacity_);
    p.drawImage(preview_bounds_, preview_);
  } else {
    p.drawImage(target, source_);
  }
  p.restore();
}

void FigureCanvas2D::paintSilhouette(QPainter& p) const {
  if (silhouette_.isNull()) return;
  const auto pos = align_frame(silhouette_frame_, landmarks_.frame);
  if (!pos) return;
  p.save();
  p.setOpacity(silhouette_opacity_);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  p.drawImage(QRectF(imageToWidget({pos->left, pos->top}),
                     QSizeF(silhouette_.size()) * (pos->scale * zoom_)), silhouette_);
  p.restore();
}

void FigureCanvas2D::paintArtGuides(QPainter& p) const {
  p.save();
  const ImageFrame& f = landmarks_.frame;
  const auto y = [this](double row) { return imageToWidget({0, row}).y(); };
  const double left = imageToWidget({0, 0}).x();
  const double right = imageToWidget({double(source_.width()), 0}).x();
  const QColor accent = palette().highlight().color();
  const double crown = y(f.crown_y), floor = y(f.floor_y);
  if (reference_cm_ > 0 && ruler().cm_per_px) {
    const double ref = y(f.floor_y - reference_cm_ / *ruler().cm_per_px);
    const double half = (floor - crown) * tolerance_;
    QColor shade = accent;
    shade.setAlpha(48);
    p.fillRect(QRectF(0, ref - half, width(), half * 2), shade);
    p.setPen(line_pen(accent, true));
    p.drawLine(QPointF(0, ref), QPointF(width(), ref));
    halo_text(p, {6, std::max(14., ref - 5)}, QStringLiteral("%1 cm").arg(reference_cm_), accent);
  }
  for (const auto guide : kGuides) {
    const bool placed = guides_.marks[static_cast<int>(guide)].has_value();
    const double row = y(guides_.row(guide, f));
    p.setPen(line_pen(kCentreColour, placed, 1));
    p.drawLine(QPointF(left, row), QPointF(right, row));
    const QString label = QString::fromLatin1(guide_name(guide));
    halo_text(p, {right - p.fontMetrics().horizontalAdvance(label) - 6, row - 4},
              label, kCentreColour);
  }
  if (const auto heads = guides_.headUnits(landmarks_)) {
    const double x = std::min(double(width() - 34), right + 8.);
    p.setPen(line_pen(kFrameColour, true, 1));
    p.drawLine(QPointF(x, crown), QPointF(x, floor));
    for (int i = 1; i <= std::min(32., *heads); ++i) {
      const double row = crown + i * (floor - crown) / *heads;
      p.drawLine(QPointF(x, row), QPointF(x + 7, row));
      halo_text(p, {x + 10, row + 4}, QString::number(i), kFrameColour);
    }
  }
  if (!profile_.is_identity()) {
    const double row = floor - (floor - crown) * profile_.height_scale;
    p.setPen(line_pen(accent, true, 2));
    p.drawLine(QPointF(left, row), QPointF(right, row));
  }
  p.restore();
}

double FigureCanvas2D::displayedEdge(Band band, bool left) const {
  const EdgeHandles& e = edges_[static_cast<int>(band)];
  const std::optional<double>& placed = left ? e.left : e.right;
  if (placed) return *placed;
  static constexpr double kHalf[3] = {0.10, 0.08, 0.11};  // of the frame height
  const double half =
      kHalf[static_cast<int>(band)] * (landmarks_.frame.floor_y - landmarks_.frame.crown_y);
  return landmarks_.frame.centre_x + (left ? -half : half);
}

void FigureCanvas2D::paintOverlay(QPainter& p) const {
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  QFont font = p.font();
  font.setPointSizeF(9.0);
  p.setFont(font);

  const ImageFrame& f = landmarks_.frame;
  const double x0 = imageToWidget({0, 0}).x();
  const double x1 = imageToWidget({static_cast<double>(source_.width()), 0}).x();
  const auto hline = [&](double row, const QPen& pen) {
    const double y = imageToWidget({0, row}).y();
    p.setPen(pen);
    p.drawLine(QPointF(x0, y), QPointF(x1, y));
    return y;
  };

  // Crown and floor.
  for (const bool crown : {true, false}) {
    const bool placed = landmarks_.is_placed(crown ? kPlacedCrown : kPlacedFloor);
    const double y = hline(crown ? f.crown_y : f.floor_y, line_pen(kFrameColour, placed));
    QString label = crown ? QStringLiteral("crown") : QStringLiteral("floor");
    if (!placed) label += QStringLiteral(" (default)");
    halo_text(p, QPointF(x0 + 4, y - 4), label, kFrameColour);
  }

  // Centre line.
  {
    const bool placed = landmarks_.is_placed(kPlacedCentre);
    const QPointF top = imageToWidget({f.centre_x, f.crown_y});
    const QPointF bottom = imageToWidget({f.centre_x, f.floor_y});
    p.setPen(line_pen(kCentreColour, placed, 1.0));
    p.drawLine(top, bottom);
  }

  // Bands, their edge handles and the preview's edges.
  const FigureProfile eff = effectiveProfile();
  const bool changed = !eff.is_identity();
  for (Band b : kBands) {
    const int i = static_cast<int>(b);
    const QColor colour = band_colour(b);
    const double row = band_row(f, landmarks_.bands[i]);
    const double y = hline(row, line_pen(colour, landmarks_.band_placed(b)));
    if (art_tools_) {
      const auto name = QString::fromLatin1(band_name(b));
      halo_text(p, QPointF(std::max(5., x0 - p.fontMetrics().horizontalAdvance(name) - 8), y + 4),
                name, colour);
    } else {
      halo_text(p, QPointF(x0 + 4, y - 5), short_label(before_[i], side_), colour);
    }
    // A11: sample ring at the station. Dragging the band line moves where we measure.
    {
      const QPointF left = imageToWidget({displayedEdge(b, true), row});
      const QPointF right = imageToWidget({displayedEdge(b, false), row});
      const double rx = std::abs(right.x() - left.x()) * 0.5;
      p.setPen(QPen(colour, 1.4));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(QPointF(0.5 * (left.x() + right.x()), y), std::max(8.0, rx), 7.0);
    }

    const EdgeHandles& e = edges_[i];
    const QPointF left = imageToWidget({displayedEdge(b, true), row});
    const QPointF right = imageToWidget({displayedEdge(b, false), row});
    if (e.placed()) {
      p.setPen(QPen(colour, 3.0));
      p.drawLine(left, right);
    }
    for (const bool is_left : {true, false}) {
      const bool placed = is_left ? e.left.has_value() : e.right.has_value();
      const QPointF c = is_left ? left : right;
      p.setPen(QPen(QColor(0, 0, 0, 220), 1.0));
      p.setBrush(placed ? QBrush(colour) : Qt::NoBrush);
      p.drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
      if (!placed) {
        p.setPen(QPen(colour, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(c.x() - 4, c.y() - 4, 8, 8));
      }
    }
    // Where the edited figure's edges land: small white ticks.
    if (changed && e.placed()) {
      p.setPen(QPen(Qt::white, 2.0));
      for (const double x : {*e.left, *e.right}) {
        const Point2 moved = apply_image(eff, f, Point2{x, row}, side_);
        const QPointF w = imageToWidget({moved.x, moved.y});
        p.drawLine(w + QPointF(0, -8), w + QPointF(0, 8));
      }
    }
  }
  p.restore();
}

void FigureCanvas2D::paintReadout(QPainter& p) const {
  p.save();
  QFont font = p.font();
  font.setPointSizeF(9.0);
  p.setFont(font);
  const QFontMetrics fm(font);
  const int pad = 6;
  const int line_h = fm.height();
  const int max_w = std::max(80, width() - 2 * pad - 8);

  // Header: view, card, ruler and pixel budget.
  QStringList head;
  head << (side_ ? QStringLiteral("SIDE view (handle distance = depth)")
                 : QStringLiteral("FRONT view (handle distance = width)"));
  {
    QString card = QStringLiteral("card %1: ").arg(
        targets_.id.empty() ? QStringLiteral("-") : QString::fromStdString(targets_.id));
    card += targets_.height_cm ? QStringLiteral("%1 cm").arg(*targets_.height_cm, 0, 'f', 0)
                               : QStringLiteral("no height_cm");
    if (!targets_.height_class.empty()) card += QStringLiteral(", ") + QString::fromStdString(targets_.height_class);
    if (!targets_.build.empty()) card += QStringLiteral(", build ") + QString::fromStdString(targets_.build);
    head << card;
  }
  const RulerScale r = ruler();
  QString ruler_line = QStringLiteral("ruler: ") + QString::fromLatin1(scale_basis_name(r.basis));
  if (r.cm_per_px) ruler_line += QStringLiteral(" %1 cm/px").arg(*r.cm_per_px, 0, 'f', 4);
  if (profileEditActive()) ruler_line += QStringLiteral("  [frozen while editing]");
  head << ruler_line << pixelBudgetText();
  if (!effectiveProfile().is_identity()) {
    head << (preview_full_ ? QStringLiteral("preview: warped over ghost")
                           : QStringLiteral("preview: fast (refining)"));
  }

  const auto draw_box = [&](const QStringList& lines, int top) {
    int w = 0;
    QStringList elided;
    for (const QString& l : lines) {
      elided << fm.elidedText(l, Qt::ElideRight, max_w);
      w = std::max(w, fm.horizontalAdvance(elided.back()));
    }
    const QRect box(pad, top, w + 2 * pad, static_cast<int>(lines.size()) * line_h + pad);
    p.fillRect(box, kPanel);
    p.setPen(kText);
    int y = top + fm.ascent() + pad / 2;
    for (const QString& l : elided) {
      p.drawText(QPoint(2 * pad, y), l);
      y += line_h;
    }
  };
  draw_box(head, pad);

  const QStringList lines = readingLines();
  draw_box(lines, height() - pad - static_cast<int>(lines.size()) * line_h - pad);
  p.restore();
}

}  // namespace rp::dashboard::figure_lab
