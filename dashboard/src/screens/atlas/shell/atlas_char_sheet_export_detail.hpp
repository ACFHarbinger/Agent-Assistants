// Internal helpers shared by the atlas_char_sheet_export*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_char_sheet_export.hpp"

#include <QCheckBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadialGradient>
#include <QRadioButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

#include "screens/atlas/tiles/atlas_poster_export.hpp"
#include "screens/atlas/tiles/atlas_poster_model.hpp"

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_char_sheet_export {

inline QColor color_gold() { return QColor(227, 184, 87); }
inline QColor color_emerald() { return QColor(86, 196, 146); }
inline QColor color_amber() { return QColor(246, 173, 120); }
inline QColor color_violet() { return QColor(156, 136, 214); }
inline QColor color_cream() { return QColor(244, 236, 224); }
inline QColor color_muted() { return QColor(180, 166, 152); }

inline QColor confidence_rim_color(const std::string& conf) {
  const QString low = QString::fromStdString(conf).trimmed().toLower();
  if (low == QStringLiteral("overseer")) return color_gold();
  if (low == QStringLiteral("doc")) return color_emerald();
  if (low == QStringLiteral("inferred")) return color_amber();
  return color_violet();
}

inline Qt::PenStyle confidence_pen_style(const std::string& conf) {
  const QString low = QString::fromStdString(conf).trimmed().toLower();
  if (low == QStringLiteral("inferred")) return Qt::DashLine;
  if (low.startsWith(QStringLiteral("open")) || low == QStringLiteral("?")) return Qt::DotLine;
  return Qt::SolidLine;
}

inline QImage crop_head_portrait(const QImage& src, int target_px) {
  if (src.isNull() || target_px <= 0) return {};
  const int w = src.width();
  const int h = src.height();
  QRect crop;
  if (h > static_cast<int>(w * 1.15)) {
    const int side = std::min(w, static_cast<int>(std::llround(h * 0.56)));
    const int x = (w - side) / 2;
    const int y = std::clamp(static_cast<int>(std::llround(h * 0.04)), 0, std::max(0, h - side));
    crop = QRect(x, y, side, side);
  } else {
    const int side = std::min(w, h);
    crop = QRect((w - side) / 2, (h - side) / 2, side, side);
  }
  return src.copy(crop)
      .scaled(target_px, target_px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
      .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

inline int draw_pill(QPainter& p,
              int x,
              int y,
              const QString& text,
              const QFont& f,
              const QColor& fg,
              const QColor& bg,
              const QColor& border,
              Qt::PenStyle pen_style = Qt::SolidLine) {
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(text) + 22;
  const int h = 28;
  const QRectF r(x, y, w, h);
  p.save();
  p.setBrush(bg);
  QPen pen(border, 1.4, pen_style);
  if (pen_style == Qt::DashLine) pen.setDashPattern({4.0, 3.0});
  p.setPen(pen);
  p.drawRoundedRect(r, 14.0, 14.0);
  p.setFont(f);
  p.setPen(fg);
  p.drawText(r, Qt::AlignCenter, text);
  p.restore();
  return w;
}

inline void draw_edge_style_glyph(QPainter& p, const QRectF& box, const CharacterSheetRelationship& rel) {
  p.save();
  const double cy = box.center().y();
  const double x0 = box.left() + 5.0;
  const double x1 = box.right() - 5.0;

  QColor col = color_gold();
  Qt::PenStyle st = Qt::SolidLine;
  if (rel.style == "dashed") {
    col = color_amber();
    st = Qt::DashLine;
  } else if (rel.style == "bidirectional") {
    col = color_emerald();
  } else if (rel.style == "undirected") {
    col = color_violet();
  }

  QPen pen(col, 2.2, st, Qt::RoundCap, Qt::RoundJoin);
  if (st == Qt::DashLine) pen.setDashPattern({5.0, 3.0});
  p.setPen(pen);
  p.drawLine(QPointF(x0, cy), QPointF(x1, cy));

  auto draw_arrow = [&](double tip_x, double dir) {
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    QPainterPath head;
    head.moveTo(tip_x, cy);
    head.lineTo(tip_x - dir * 7.5, cy - 4.5);
    head.lineTo(tip_x - dir * 7.5, cy + 4.5);
    head.closeSubpath();
    p.drawPath(head);
  };

  if (rel.style == "bidirectional") {
    draw_arrow(x1, 1.0);
    draw_arrow(x0, -1.0);
  } else if (rel.style == "undirected") {
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(QPointF(x0, cy), 3.2, 3.2);
    p.drawEllipse(QPointF(x1, cy), 3.2, 3.2);
  } else {
    if (rel.outgoing) {
      draw_arrow(x1, 1.0);
    } else {
      draw_arrow(x0, -1.0);
    }
  }
  p.restore();
}

inline void paint_sheet_caption_bar(QPainter& p,
                             const QRectF& bar,
                             const CharacterSheetCaption& cap,
                             const QFont& base_font,
                             bool safe_share) {
  p.save();
  p.fillRect(bar, QColor(18, 13, 22));
  p.setPen(QPen(QColor(227, 184, 87, 165), 1.5));
  p.drawLine(bar.topLeft(), bar.topRight());

  const double pad_x = 22.0;
  QFont badge_f = base_font;
  badge_f.setBold(true);
  badge_f.setPixelSize(13);
  const QFontMetrics bfm(badge_f);
  const QString badge_q = QString::fromStdString(cap.badge_text);
  const double bw = bfm.horizontalAdvance(badge_q) + 22.0;
  const double bh = 30.0;
  const QRectF badge_rect(bar.left() + pad_x, bar.top() + (bar.height() - bh) * 0.5, bw, bh);

  p.setBrush(QColor(58, 22, 28, 244));
  p.setPen(QPen(QColor(235, 118, 102), 1.4));
  p.drawRoundedRect(badge_rect, 7.0, 7.0);
  p.setFont(badge_f);
  p.setPen(QColor(255, 226, 214));
  p.drawText(badge_rect, Qt::AlignCenter, badge_q);

  QFont text_f = base_font;
  text_f.setBold(false);
  text_f.setPixelSize(13);
  const QFontMetrics tfm(text_f);
  const QString right_q = QString::fromStdString(cap.right_text);
  const double rw = tfm.horizontalAdvance(right_q) + 10.0;
  const QRectF right_rect(bar.right() - pad_x - rw, bar.top(), rw, bar.height());
  p.setFont(text_f);
  p.setPen(safe_share ? color_amber() : QColor(205, 196, 184));
  p.drawText(right_rect, Qt::AlignRight | Qt::AlignVCenter, right_q);

  const double left_x = badge_rect.right() + 14.0;
  const double left_w = std::max(60.0, right_rect.left() - left_x - 14.0);
  const QString left_q = tfm.elidedText(QString::fromStdString(cap.left_text), Qt::ElideRight,
                                        static_cast<int>(left_w));
  p.setPen(color_cream());
  p.drawText(QRectF(left_x, bar.top(), left_w, bar.height()), Qt::AlignLeft | Qt::AlignVCenter,
             left_q);
  p.restore();
}

}  // namespace detail_atlas_char_sheet_export

}  // namespace rp::dashboard::atlas_shell
