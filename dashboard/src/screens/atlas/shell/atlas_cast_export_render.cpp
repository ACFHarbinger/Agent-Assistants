#include "screens/atlas/shell/atlas_cast_export.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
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
#include <system_error>
#include <utility>

#include "screens/atlas/tiles/atlas_poster_export.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

QColor color_gold() { return QColor(227, 184, 87); }
QColor color_emerald() { return QColor(86, 196, 146); }
QColor color_amber() { return QColor(246, 173, 120); }
QColor color_violet() { return QColor(156, 136, 214); }
QColor color_cream() { return QColor(244, 236, 224); }
QColor color_muted() { return QColor(180, 166, 152); }

QColor confidence_accent_color(const std::string& conf) {
  const QString low = QString::fromStdString(conf).trimmed().toLower();
  if (low == QStringLiteral("overseer")) return color_gold();
  if (low == QStringLiteral("doc")) return color_emerald();
  if (low == QStringLiteral("inferred")) return color_amber();
  return color_violet();
}

Qt::PenStyle confidence_pen_style(const std::string& conf) {
  const QString low = QString::fromStdString(conf).trimmed().toLower();
  if (low == QStringLiteral("inferred")) return Qt::DashLine;
  if (low.startsWith(QStringLiteral("open")) || low == QStringLiteral("?")) return Qt::DotLine;
  return Qt::SolidLine;
}

QColor kind_badge_accent(const std::string& kind) {
  const QString low = QString::fromStdString(kind).trimmed().toLower();
  if (low == QStringLiteral("playable")) return color_gold();
  if (low == QStringLiteral("boss")) return QColor(235, 118, 102);
  if (low == QStringLiteral("elite")) return color_amber();
  if (low == QStringLiteral("figure")) return color_emerald();
  return color_violet();
}

QImage crop_head_portrait(const QImage& src, int target_px) {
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

int measure_pill_width(const QString& text, const QFont& f, int pad_x = 18) {
  return QFontMetrics(f).horizontalAdvance(text) + pad_x;
}

void draw_centered_pill(QPainter& p,
                        const QRectF& rect,
                        const QString& text,
                        const QFont& f,
                        const QColor& fg,
                        const QColor& bg,
                        const QColor& border,
                        Qt::PenStyle pen_style = Qt::SolidLine) {
  p.save();
  p.setBrush(bg);
  QPen pen(border, 1.25, pen_style);
  if (pen_style == Qt::DashLine) pen.setDashPattern({4.0, 3.0});
  if (pen_style == Qt::DotLine) pen.setDashPattern({2.0, 3.0});
  p.setPen(pen);
  p.drawRoundedRect(rect, rect.height() * 0.5, rect.height() * 0.5);
  p.setFont(f);
  p.setPen(fg);
  p.drawText(rect, Qt::AlignCenter, text);
  p.restore();
}

void paint_contact_footer_bar(QPainter& p,
                              const QRectF& bar,
                              const ContactSheetCaption& cap,
                              const QFont& base_font,
                              bool safe_share) {
  p.save();
  p.fillRect(bar, QColor(18, 13, 22));
  p.setPen(QPen(QColor(227, 184, 87, 165), 1.5));
  p.drawLine(bar.topLeft(), bar.topRight());

  const double pad_x = 24.0;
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

void paint_contact_tile(QPainter& p,
                        const ContactSheetTileRect& tr,
                        const CharacterSheetExportSnapshot& snap,
                        bool spec_safe_share,
                        int scale,
                        const QFont& base_font) {
  const bool eff_safe = spec_safe_share || snap.safe_share;
  const PortraitVisualState pstate = portrait_visual_state(snap.data.portrait, eff_safe);
  const std::string tier_badge = portrait_tier_badge(snap.data.portrait, eff_safe);

  // Rule 7 defense-in-depth: NEVER paint unmasked above-T0 / unknown-tier pixels when Safe Share
  // is active!
  QImage eff_portrait = snap.portrait_image;
  if (eff_safe && pstate == PortraitVisualState::SafeMasked && !snap.portrait_is_server_mask) {
    eff_portrait = QImage();
  }
  if (pstate == PortraitVisualState::Missing) {
    eff_portrait = QImage();
  }

  const QColor conf_col = confidence_accent_color(snap.data.confidence);
  const Qt::PenStyle conf_pen = confidence_pen_style(snap.data.confidence);

  const QRectF card(tr.x, tr.y, tr.w, tr.h);
  p.save();
  p.setBrush(QColor(30, 22, 37, 245));
  p.setPen(QPen(QColor(82, 62, 92, 220), 1.3));
  p.drawRoundedRect(card, 14.0, 14.0);

  // Subtle top accent hairline keyed to confidence color.
  p.save();
  QPainterPath clip_card;
  clip_card.addRoundedRect(card.adjusted(1.0, 1.0, -1.0, -1.0), 13.0, 13.0);
  p.setClipPath(clip_card);
  p.fillRect(QRectF(card.left(), card.top(), card.width(), 4.0),
             QColor(conf_col.red(), conf_col.green(), conf_col.blue(), 190));
  p.restore();

  // Centered circular portrait medallion (136x136 logical px).
  const double d = 136.0;
  const double px = card.center().x() - d * 0.5;
  const double py = card.top() + 20.0;
  const QRectF circle(px, py, d, d);

  p.save();
  QPainterPath circle_clip;
  circle_clip.addEllipse(circle);
  p.setClipPath(circle_clip);

  if (pstate == PortraitVisualState::SafeMasked) {
    if (!eff_portrait.isNull() && snap.portrait_is_server_mask) {
      const QImage cropped =
          crop_head_portrait(eff_portrait, static_cast<int>(std::llround(d * scale)));
      p.drawImage(circle, cropped);
      p.fillRect(circle, QColor(24, 16, 30, 75));
    } else {
      QRadialGradient veil(circle.center(), d * 0.65);
      veil.setColorAt(0.0, QColor(62, 46, 72));
      veil.setColorAt(1.0, QColor(28, 20, 36));
      p.fillRect(circle, veil);
      // Subtle diagonal veil lines to read immediately as Safe Share mask.
      p.setPen(QPen(QColor(246, 173, 120, 36), 2.0));
      for (double offset = -d; offset < d * 1.5; offset += 16.0) {
        p.drawLine(QPointF(circle.left() + offset, circle.top()),
                   QPointF(circle.left() + offset - d * 0.7, circle.bottom()));
      }
    }
    QFont mask_f = base_font;
    mask_f.setBold(true);
    mask_f.setPixelSize(14);
    p.setFont(mask_f);
    p.setPen(color_amber());
    p.drawText(circle.adjusted(8, 0, -8, -10), Qt::AlignCenter, QStringLiteral("SAFE SHARE"));
    QFont sub_f = base_font;
    sub_f.setPixelSize(11);
    p.setFont(sub_f);
    p.setPen(QColor(225, 205, 190));
    p.drawText(circle.adjusted(8, 22, -8, 0), Qt::AlignCenter, QStringLiteral("T0 MASK"));
  } else if (pstate == PortraitVisualState::Missing || eff_portrait.isNull()) {
    QRadialGradient mg(circle.center(), d * 0.65);
    mg.setColorAt(0.0, QColor(52, 40, 74));
    mg.setColorAt(1.0, QColor(26, 20, 40));
    p.fillRect(circle, mg);
    QFont qf = base_font;
    qf.setBold(true);
    qf.setPixelSize(48);
    p.setFont(qf);
    p.setPen(color_violet());
    const QString initials = snap.data.portrait_initials.empty()
                                 ? QStringLiteral("?")
                                 : QString::fromStdString(snap.data.portrait_initials);
    p.drawText(circle, Qt::AlignCenter, initials);
  } else {
    const QImage cropped =
        crop_head_portrait(eff_portrait, static_cast<int>(std::llround(d * scale)));
    p.drawImage(circle, cropped);
  }
  p.restore();

  // Medallion outer ring keyed to confidence (or amber for Safe Share masked).
  QColor rim_col = (pstate == PortraitVisualState::SafeMasked) ? color_amber() : conf_col;
  Qt::PenStyle rim_style =
      (pstate == PortraitVisualState::Missing) ? Qt::DotLine : conf_pen;
  QPen rim_pen(rim_col, 2.8, rim_style);
  if (rim_style == Qt::DashLine) rim_pen.setDashPattern({5.0, 3.0});
  if (rim_style == Qt::DotLine) rim_pen.setDashPattern({2.0, 3.5});
  p.setBrush(Qt::NoBrush);
  p.setPen(rim_pen);
  p.drawEllipse(circle.adjusted(1.4, 1.4, -1.4, -1.4));

  // Tier pill anchored at bottom-right of medallion.
  {
    QFont tf = base_font;
    tf.setBold(true);
    tf.setPixelSize(10);
    const QString tq = QString::fromStdString(tier_badge.empty() ? "?" : tier_badge);
    const int tw = std::max(30, measure_pill_width(tq, tf, 14));
    const QRectF trect(circle.right() - tw + 6.0, circle.bottom() - 22.0, tw, 20.0);
    const bool is_mask = (pstate == PortraitVisualState::SafeMasked);
    const QColor tbg = is_mask ? QColor(58, 34, 24, 245) : QColor(24, 18, 32, 245);
    const QColor tborder = is_mask ? color_amber() : color_gold();
    const QColor tfg = is_mask ? color_amber() : color_cream();
    draw_centered_pill(p, trect, tq, tf, tfg, tbg, tborder);
  }

  // Character name (up to 2 lines, bold cream, centered).
  QFont name_f = base_font;
  name_f.setBold(true);
  name_f.setPixelSize(16);
  p.setFont(name_f);
  p.setPen(color_cream());
  const QRectF name_rect(card.left() + 14.0, circle.bottom() + 12.0, card.width() - 28.0, 44.0);
  const QString raw_name = QString::fromStdString(snap.data.name.empty() ? snap.data.id
                                                                         : snap.data.name);
  p.drawText(name_rect, Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextWordWrap, raw_name);

  // Kind (+ Squad) pill row.
  QFont pill_f = base_font;
  pill_f.setBold(true);
  pill_f.setPixelSize(11);
  const QString kind_q = QString::fromStdString(
      snap.data.kind_label.empty() ? display_character_kind(snap.data.kind)
                                   : snap.data.kind_label);
  const QColor kind_col = kind_badge_accent(snap.data.kind);
  const int kw = measure_pill_width(kind_q, pill_f, 16);
  const bool has_squad = (snap.data.squad > 0);
  const QString squad_q = has_squad ? QStringLiteral("Squad %1").arg(snap.data.squad) : QString();
  const int sw = has_squad ? measure_pill_width(squad_q, pill_f, 16) : 0;
  const int row_gap = has_squad ? 8 : 0;
  const double row_w = kw + row_gap + sw;
  const double row_x = card.center().x() - row_w * 0.5;
  const double row_y = name_rect.bottom() + 8.0;

  draw_centered_pill(p, QRectF(row_x, row_y, kw, 22.0), kind_q, pill_f, kind_col,
                     QColor(kind_col.red(), kind_col.green(), kind_col.blue(), 28), kind_col);
  if (has_squad) {
    draw_centered_pill(p, QRectF(row_x + kw + row_gap, row_y, sw, 22.0), squad_q, pill_f,
                       color_gold(), QColor(58, 42, 20, 220), color_gold());
  }

  // Confidence chip row.
  const QString conf_q = QString::fromStdString(display_confidence(snap.data.confidence));
  const int cw = measure_pill_width(conf_q, pill_f, 18);
  const double conf_y = row_y + 28.0;
  draw_centered_pill(p, QRectF(card.center().x() - cw * 0.5, conf_y, cw, 22.0), conf_q, pill_f,
                     conf_col, QColor(conf_col.red(), conf_col.green(), conf_col.blue(), 24),
                     conf_col, conf_pen);

  // Subtle canon metadata footer inside tile (home pins / relationships / open questions).
  QStringList meta_parts;
  if (!snap.data.home_pins.empty()) {
    meta_parts << QStringLiteral("%1 pin%2")
                      .arg(snap.data.home_pins.size())
                      .arg(snap.data.home_pins.size() == 1 ? "" : "s");
  }
  if (!snap.data.relationships.empty()) {
    meta_parts << QStringLiteral("%1 link%2")
                      .arg(snap.data.relationships.size())
                      .arg(snap.data.relationships.size() == 1 ? "" : "s");
  }
  if (snap.data.open_questions_loaded && snap.data.open_questions_count > 0) {
    meta_parts << QStringLiteral("%1 open Q%2")
                      .arg(snap.data.open_questions_count)
                      .arg(snap.data.open_questions_count == 1 ? "" : "s");
  }
  if (!meta_parts.isEmpty()) {
    QFont meta_f = base_font;
    meta_f.setPixelSize(11);
    p.setFont(meta_f);
    p.setPen(color_muted());
    p.drawText(QRectF(card.left() + 12.0, conf_y + 26.0, card.width() - 24.0, 20.0),
               Qt::AlignCenter, meta_parts.join(QStringLiteral(" · ")));
  }

  p.restore();
}

}  // namespace

QImage render_contact_sheet_image(
    const std::vector<CharacterSheetExportSnapshot>& snaps,
    const CastExportSpec& spec,
    QString* error_out,
    const std::function<void(int percent, const QString& stage)>& on_progress,
    const std::atomic<bool>* cancel_flag) {
  auto fail = [&](const QString& msg) -> QImage {
    if (error_out) *error_out = msg;
    return {};
  };
  auto cancelled = [&]() { return cancel_flag && cancel_flag->load(); };
  auto report = [&](int pct, const QString& stage) {
    if (on_progress) on_progress(pct, stage);
  };

  if (snaps.empty()) {
    return fail(QStringLiteral("Cannot render contact sheet: no characters matched the filter."));
  }
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  CastExportSpec eff_spec = spec;
  eff_spec.scale = std::clamp(spec.scale, 1, 2);
  bool any_snap_safe = false;
  for (const auto& s : snaps) {
    if (s.safe_share) {
      any_snap_safe = true;
      break;
    }
  }
  eff_spec.safe_share = spec.safe_share || any_snap_safe;

  const ContactSheetLayout layout = compute_contact_sheet_layout(
      static_cast<int>(snaps.size()), eff_spec.contact_columns, eff_spec.scale);

  report(10, QStringLiteral("Allocating %1×%2 contact sheet…").arg(layout.out_w).arg(layout.out_h));
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  QImage img(layout.out_w, layout.out_h, QImage::Format_ARGB32_Premultiplied);
  if (img.isNull()) {
    return fail(QStringLiteral("Failed to allocate contact sheet image buffer."));
  }
  img.fill(QColor(15, 11, 19));

  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.scale(layout.scale, layout.scale);

  const QFont base_font = snaps.front().base_font;
  const double lw = static_cast<double>(layout.logical_w);
  const double lh = static_cast<double>(layout.logical_h);

  // Velvet atmospheric background.
  QRadialGradient bg(QPointF(lw * 0.5, 140.0), std::max(lw, lh) * 0.85);
  bg.setColorAt(0.0, QColor(36, 24, 44));
  bg.setColorAt(0.55, QColor(20, 14, 26));
  bg.setColorAt(1.0, QColor(13, 9, 17));
  p.fillRect(QRectF(0, 0, lw, lh), bg);

  // Subtle gold perimeter frame.
  p.setPen(QPen(QColor(227, 184, 87, 90), 1.5));
  p.setBrush(Qt::NoBrush);
  p.drawRect(QRectF(0.75, 0.75, lw - 1.5, lh - 1.5));

  // Header band.
  const double pad = static_cast<double>(layout.outer_pad);
  QFont eyebrow_f = base_font;
  eyebrow_f.setBold(true);
  eyebrow_f.setPixelSize(12);
  eyebrow_f.setLetterSpacing(QFont::PercentageSpacing, 112.0);
  p.setFont(eyebrow_f);
  p.setPen(color_gold());
  p.drawText(QRectF(pad, 20.0, lw - pad * 2.0, 20.0), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("LORE ATLAS · CAST CONTACT SHEET"));

  QFont title_f = base_font;
  title_f.setBold(true);
  title_f.setPixelSize(28);
  p.setFont(title_f);
  p.setPen(color_cream());
  const QString filter_q = QString::fromStdString(format_cast_filter_label(eff_spec.filter));
  p.drawText(QRectF(pad, 44.0, lw - pad * 2.0 - 260.0, 38.0), Qt::AlignLeft | Qt::AlignVCenter,
             filter_q);

  // Right-aligned header summary pills (count + optional Safe Share badge).
  QFont hpill_f = base_font;
  hpill_f.setBold(true);
  hpill_f.setPixelSize(12);
  const QString count_q = QStringLiteral("%1 character%2")
                              .arg(snaps.size())
                              .arg(snaps.size() == 1 ? "" : "s");
  double rx = lw - pad;
  if (eff_spec.safe_share) {
    const QString safe_q = QStringLiteral("SAFE SHARE · T0 MASK");
    const int sw = measure_pill_width(safe_q, hpill_f, 20);
    rx -= sw;
    draw_centered_pill(p, QRectF(rx, 48.0, sw, 28.0), safe_q, hpill_f, color_amber(),
                       QColor(60, 34, 24, 240), color_amber());
    rx -= 10.0;
  }
  {
    const int cw = measure_pill_width(count_q, hpill_f, 20);
    rx -= cw;
    draw_centered_pill(p, QRectF(rx, 48.0, cw, 28.0), count_q, hpill_f, color_gold(),
                       QColor(46, 34, 24, 240), color_gold());
  }

  // Header gold divider line.
  p.setPen(QPen(QColor(227, 184, 87, 130), 1.4));
  p.drawLine(QPointF(pad, layout.header_h - 6.0), QPointF(lw - pad, layout.header_h - 6.0));

  // Paint character tiles.
  const std::size_t n = snaps.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (cancelled()) return fail(QStringLiteral("Export cancelled."));
    paint_contact_tile(p, layout.tiles[i], snaps[i], eff_spec.safe_share, layout.scale, base_font);
    const int pct = 15 + static_cast<int>((75.0 * static_cast<double>(i + 1)) /
                                          static_cast<double>(n));
    report(pct, QStringLiteral("Contact sheet tile %1/%2…").arg(i + 1).arg(n));
  }

  // Mandatory INTERNAL ONLY footer bar.
  const ContactSheetCaption cap = format_contact_sheet_caption(eff_spec, layout);
  const QRectF footer(0.0, lh - layout.footer_h, lw, layout.footer_h);
  paint_contact_footer_bar(p, footer, cap, base_font, eff_spec.safe_share);

  p.end();
  report(95, QStringLiteral("Contact sheet rendered."));
  return img;
}

// ===========================================================================
// AtlasCastExporter (off-UI-thread batch worker)
// ===========================================================================

}  // namespace rp::dashboard::atlas_shell
