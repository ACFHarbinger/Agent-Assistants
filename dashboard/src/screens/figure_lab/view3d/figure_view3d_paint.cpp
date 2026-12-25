// FigureView3D: the picture (CPU raster from the core) and the overlay drawn over it.

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "screens/figure_lab/core/honest.hpp"
#include "screens/figure_lab/view3d/figure_view3d.hpp"

namespace rp::dashboard::figure_lab {

namespace {

const QColor kBackground(0x1b, 0x1d, 0x22);
const QColor kText(0xe6, 0xe6, 0xe6);
const QColor kDim(0x9a, 0xa0, 0xa8);
const QColor kGhost(0x58, 0xc4, 0xf0);
const QColor kGood(0x7b, 0xd8, 0x8f);
const QColor kLow(0xf0, 0xb3, 0x5a);
const QColor kUnreliable(0xef, 0x6b, 0x6b);

QColor confidence_colour(Confidence c) {
  switch (c) {
    case Confidence::Good: return kGood;
    case Confidence::Low: return kLow;
    case Confidence::Unreliable: return kUnreliable;
  }
  return kDim;
}

QString num(double v, int decimals = 1) { return QString::number(v, 'f', decimals); }

// "27.1 cm" with a scale, else "13.1 %H" (share of the original figure's height).
QString length_text(double units, const std::optional<double>& cm, double ref_height) {
  if (cm) return num(*cm) + QStringLiteral(" cm");
  if (ref_height > 0) return num(units / ref_height * 100.0) + QStringLiteral(" %H");
  return num(units, 3);
}

// The most specific reason: one that is not about defaults or the missing scale, which the
// header already says.
QString main_reason(const Measurement& m) {
  for (const auto& r : m.reasons) {
    if (r.find("not a placed landmark") != std::string::npos) continue;
    if (r.find("no scale basis") != std::string::npos) continue;
    return QString::fromStdString(r);
  }
  return m.reasons.empty() ? QString() : QString::fromStdString(m.reasons.front());
}

void text_box(QPainter& p, const QPoint& top_left, const QStringList& lines, const QList<QColor>& colours) {
  const QFontMetrics fm(p.font());
  int w = 0;
  for (const auto& l : lines) w = std::max(w, fm.horizontalAdvance(l));
  const int h = fm.height() * static_cast<int>(lines.size());
  p.fillRect(QRect(top_left.x() - 4, top_left.y() - 2, w + 8, h + 4), QColor(0, 0, 0, 150));
  for (int i = 0; i < lines.size(); ++i) {
    p.setPen(i < colours.size() ? colours[i] : kText);
    p.drawText(QPoint(top_left.x(), top_left.y() + fm.ascent() + i * fm.height()), lines[i]);
  }
}

}  // namespace

int FigureView3D::labelColumnWidth(int image_width) const {
  // Labels get a column of their own when there is room; else they sit over the picture.
  if (!overlay_ || image_width < 420) return 0;
  return std::clamp(image_width * 32 / 100, 170, 260);
}

QImage FigureView3D::compose(const QSize& size, double yaw_deg, FigureView label_view) {
  const int w = std::max(1, size.width()), h = std::max(1, size.height());
  QImage image(w, h, QImage::Format_ARGB32);
  if (!hasModel()) {
    image.fill(kBackground);
    QPainter p(&image);
    p.setPen(kDim);
    p.drawText(image.rect(), Qt::AlignCenter | Qt::TextWordWrap,
               error_.isEmpty() ? QStringLiteral("No model loaded") : QStringLiteral("Model not read: ") + error_);
    return image;
  }
  RasterFrame frame = fit_frame(w, h, original_, yaw_deg, 1.15, 20, 64, labelColumnWidth(w));
  frame.camera_distance = camera_distance_;
  if (original_.height > 0) frame.look_y = 0.5 * original_.height;
  last_px_per_unit_ = frame.px_per_unit;
  RenderOptions options;
  options.ghost = ghost_;
  options.ghost_opacity = ghost_opacity_;
  options.light = light_;
  options.wire = wire_;
  const std::vector<std::uint8_t>* mask = ghost_ ? &ghostMask(frame) : nullptr;
  const FigureImage img = render_figure(&shownMesh(), mask, frame, options);
  for (int y = 0; y < h; ++y) {
    std::memcpy(image.scanLine(y), img.argb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w),
                static_cast<std::size_t>(w) * sizeof(std::uint32_t));
  }
  if (mirror_) {
    QImage mirrored = image.flipped(Qt::Horizontal);
    QPainter mp(&image);
    mp.setOpacity(0.35);
    mp.drawImage(0, 0, mirrored);
  }
  if (overlay_) paintOverlay(image, frame, label_view);
  return image;
}

void FigureView3D::paintOverlay(QImage& image, const RasterFrame& frame, FigureView label_view) const {
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing, true);
  QFont font = p.font();
  font.setPixelSize(12);
  p.setFont(font);
  const QFontMetrics fm(font);
  const ScaleInfo& scale = readings_.scale;
  const double H = original_.height;
  const double yaw = frame.yaw_deg;
  const bool turning = std::abs(yaw - view_yaw_degrees(label_view)) > 1e-6;
  const bool locked = cameraLocked();

  // ---- header: view, model, scale basis, pixel budget ---------------------------------------
  {
    QStringList lines;
    QList<QColor> colours;
    QString view_text = QString::fromLatin1(view_name(label_view));
    if (turning) view_text = QStringLiteral("turntable %1°").arg(num(std::fmod(yaw + 360.0, 360.0), 0));
    lines << QStringLiteral("%1 · %2 · %3 triangles")
                 .arg(view_text, label_.isEmpty() ? QStringLiteral("model") : label_)
                 .arg(original_.triangle_count());
    colours << kText;
    lines << QStringLiteral("scale: %1 · %2")
                 .arg(QString::fromLatin1(scale_basis_name(scale.basis)), QString::fromStdString(scale.note));
    colours << (scale.basis == ScaleBasis::None ? kLow : kDim);
    if (!locked) {
      lines << QStringLiteral("measurement camera off preset: mm and %H blank");
    } else if (const auto mm = mm_per_pixel(scale, frame.px_per_unit)) {
      lines << QStringLiteral("1 px = %1 mm").arg(num(*mm, 1));
    } else {
      lines << QStringLiteral("1 px = %1 %H (no scale: ratios only)").arg(num(100.0 / (H * frame.px_per_unit), 2));
    }
    colours << kDim;
    if (original_.truncated) {
      lines << QStringLiteral("mesh cut short at %1 triangles: every reading is unreliable")
                   .arg(original_.triangle_count());
      colours << kUnreliable;
    }
    if (ghost_) {
      lines << QStringLiteral("cyan ghost = the original mesh");
      colours << kGhost;
    }
    if (editing_) {
      lines << QStringLiteral("ruler frozen while editing");
      colours << kGhost;
    }
    text_box(p, QPoint(8, 6), lines, colours);
  }

  // ---- ruler: the original figure's floor to crown, in cm or %H (frozen) ---------------------
  {
    const double x = 30.0;
    const double y0 = frame.screen_y(0), y1 = frame.screen_y(H);
    p.setPen(QPen(kDim, 1.0));
    p.drawLine(QPointF(x, y0), QPointF(x, y1));
    QFont small = font;
    small.setPixelSize(10);
    p.setFont(small);
    // Ticks run to the taller of the original and the shown figure, so a stretched figure
    // can be read against the frozen ruler; the axis line marks the original's crown.
    const double top = std::max(H, shownMesh().height);
    if (!locked) {
      p.drawText(QPointF(2, y1 - 6), QStringLiteral("—"));
    } else if (scale.cm_per_unit) {
      const double total_cm = top * *scale.cm_per_unit;
      for (int cm = 0; cm <= static_cast<int>(total_cm) + 1; cm += 10) {
        const double y = frame.screen_y(cm / *scale.cm_per_unit);
        if (y < frame.screen_y(top) - 1) break;
        const bool major = cm % 50 == 0;
        p.drawLine(QPointF(x - (major ? 8 : 4), y), QPointF(x, y));
        if (major) p.drawText(QPointF(2, y + 4), QString::number(cm));
      }
      p.drawText(QPointF(2, y1 - 6), QStringLiteral("cm"));
      // The card's height, when the model is in metres and differs from it (F1).
      if (scale.basis == ScaleBasis::ModelMetres && scale.card_height_cm) {
        const double yc = frame.screen_y(*scale.card_height_cm / *scale.cm_per_unit);
        p.setPen(QPen(kGhost, 1.0, Qt::DashLine));
        p.drawLine(QPointF(x, yc), QPointF(x + 18, yc));
        p.drawText(QPointF(x + 20, yc + 4), QStringLiteral("card %1").arg(num(*scale.card_height_cm, 0)));
      }
    } else if (locked) {
      for (int pct = 0; pct <= static_cast<int>(top / H * 100.0 + 1e-9); pct += 10) {
        const double y = frame.screen_y(H * pct / 100.0);
        p.drawLine(QPointF(x - (pct % 50 == 0 ? 8 : 4), y), QPointF(x, y));
        if (pct % 50 == 0) p.drawText(QPointF(2, y + 4), QString::number(pct));
      }
      p.drawText(QPointF(2, y1 - 6), QStringLiteral("%H"));
    }
    p.setFont(font);
  }

  // ---- bands ---------------------------------------------------------------------------------
  const FigureMesh& shown = shownMesh();
  const double radius = std::max(shown.radius, original_.radius);
  const double fig_left = frame.floor_x - radius * frame.px_per_unit;
  const double fig_right = frame.floor_x + radius * frame.px_per_unit;
  const bool front_like = std::abs(std::remainder(yaw, 180.0)) < 1e-6;   // front or back
  const bool side_like = std::abs(std::remainder(yaw - 90.0, 180.0)) < 1e-6;
  const bool depth_first = side_like;
  const int column = labelColumnWidth(image.width());
  const int label_x = column > 0 ? image.width() - column + 4 : std::min(static_cast<int>(fig_right) + 10, image.width() - 230);
  const int label_w = std::max(80, image.width() - label_x - 8);
  int last_label_bottom = -1000;
  for (Band b : kBands) {
    const MeshBandReading& now = readings_.adjusted[static_cast<std::size_t>(b)];
    const MeshBandReading& was = readings_.original[static_cast<std::size_t>(b)];
    const QColor colour = confidence_colour(now.m.confidence);
    const double y = frame.screen_y(now.y_units);
    // A11: sample ring at the station. Dragging the ring moves where we measure.
    if (front_like || side_like) {
      const double rx = 0.5 * (front_like ? now.m.width_units : now.m.depth_units) * frame.px_per_unit;
      const double ry = std::max(4.0, 0.012 * H * frame.px_per_unit);
      p.setPen(QPen(colour, 1.6));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(QPointF(frame.floor_x, y), std::max(6.0, rx), ry);
    }
    // The band line across the figure to its label, dashed when the reading is unreliable.
    p.setPen(QPen(colour, 1.0, now.m.confidence == Confidence::Unreliable ? Qt::DashLine : Qt::SolidLine));
    p.drawLine(QPointF(fig_left, y), QPointF(std::max(fig_right, static_cast<double>(label_x) - 4), y));
    // The measured span: the body part's extent across the screen in front/back or side.
    if (front_like || side_like) {
      double a = 0, c = 0;
      if (front_like) {
        a = frame.screen_x(now.body_min_x, 0);
        c = frame.screen_x(now.body_max_x, 0);
      } else {
        a = frame.screen_x(0, now.body_min_z);
        c = frame.screen_x(0, now.body_max_z);
      }
      p.setPen(QPen(colour, 2.5));
      p.drawLine(QPointF(a, y), QPointF(c, y));
      p.drawLine(QPointF(a, y - 5), QPointF(a, y + 5));
      p.drawLine(QPointF(c, y - 5), QPointF(c, y + 5));
    }
    // Where the band was before a height change.
    if (std::abs(was.y_units - now.y_units) > 1e-9) {
      const double yw = frame.screen_y(was.y_units);
      p.setPen(QPen(kGhost, 1.0, Qt::DotLine));
      p.drawLine(QPointF(fig_left, yw), QPointF(fig_right, yw));
    }

    // Label: reading, what it was, confidence and target, then the reasons one per line.
    const QString w_now = locked ? length_text(now.m.width_units, now.m.width_cm, H) : QStringLiteral("—");
    const QString d_now = locked ? length_text(now.m.depth_units, now.m.depth_cm, H) : QStringLiteral("—");
    const QString name = QString::fromLatin1(band_name(b)).toUpper();
    QStringList lines;
    QList<QColor> colours;
    lines << (depth_first ? QStringLiteral("%1  d %2 · w %3").arg(name, d_now, w_now)
                          : QStringLiteral("%1  w %2 · d %3").arg(name, w_now, d_now));
    colours << kText;
    const bool changed = std::abs(now.m.width_units - was.m.width_units) > 1e-6 * std::max(1.0, H) ||
                         std::abs(now.m.depth_units - was.m.depth_units) > 1e-6 * std::max(1.0, H);
    if (changed) {
      const QString w_was = length_text(was.m.width_units, was.m.width_cm, H);
      const QString d_was = length_text(was.m.depth_units, was.m.depth_cm, H);
      lines << (depth_first ? QStringLiteral("was d %1 · w %2").arg(d_was, w_was)
                            : QStringLiteral("was w %1 · d %2").arg(w_was, d_was));
      colours << kGhost;
    }
    const QString target = now.target == "no target" ? QStringLiteral("no target")
                                                     : QStringLiteral("card: %1").arg(QString::fromStdString(now.target));
    lines << QStringLiteral("%1 · %2").arg(QString::fromLatin1(confidence_name(now.m.confidence)), target);
    colours << colour;
    const QString why = main_reason(now.m);
    if (!why.isEmpty() && now.m.confidence != Confidence::Good) {
      const QStringList parts = why.split(QStringLiteral("; "));
      for (int i = 0; i < parts.size() && i < 2; ++i) {
        lines << parts[i];
        colours << colour;
      }
    }
    for (auto& l : lines) l = fm.elidedText(l, Qt::ElideRight, label_w);
    int top = static_cast<int>(y) - fm.height();
    if (top < last_label_bottom + 4) top = last_label_bottom + 4;
    text_box(p, QPoint(std::max(8, label_x), top), lines, colours);
    last_label_bottom = top + fm.height() * static_cast<int>(lines.size());
  }

  // ---- footer: ratios -------------------------------------------------------------------------
  {
    const auto wh = width_ratio(readings_.adjusted, Band::Waist, Band::Hips);
    const auto wh0 = width_ratio(readings_.original, Band::Waist, Band::Hips);
    const auto bw = width_ratio(readings_.adjusted, Band::Bust, Band::Waist);
    QString line = QStringLiteral("waist:hips %1").arg(wh ? num(*wh, 2) : QStringLiteral("–"));
    if (wh && wh0 && std::abs(*wh - *wh0) > 5e-4) line += QStringLiteral(" (was %1)").arg(num(*wh0, 2));
    line += QStringLiteral(" · bust:waist %1").arg(bw ? num(*bw, 2) : QStringLiteral("–"));
    line += QStringLiteral(" · widths are the body at the band");
    text_box(p, QPoint(8, image.height() - fm.height() - 6), {line}, {kDim});
  }
}

}  // namespace rp::dashboard::figure_lab
