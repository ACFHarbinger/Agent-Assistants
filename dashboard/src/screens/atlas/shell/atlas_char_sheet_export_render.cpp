#include "screens/atlas/shell/atlas_char_sheet_export_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_char_sheet_export;

QImage render_character_sheet_image(
    const CharacterSheetExportSnapshot& snap,
    const CharacterSheetSpec& spec,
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

  if (snap.data.id.empty() && snap.data.name.empty()) {
    return fail(QStringLiteral("Cannot export character sheet: no character selected."));
  }
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  // Never downgrade Safe Share below the snapshot's enforced Safe Share state (Rule 7).
  CharacterSheetSpec eff_spec = spec;
  eff_spec.scale = std::clamp(spec.scale, 1, 2);
  eff_spec.safe_share = spec.safe_share || snap.safe_share;

  CharacterSheetData eff_data = snap.data;
  eff_data.portrait_state = portrait_visual_state(eff_data.portrait, eff_spec.safe_share);
  eff_data.portrait_tier_badge = portrait_tier_badge(eff_data.portrait, eff_spec.safe_share);

  // Rule 7 Defense in Depth: NEVER paint unmasked above-T0 or unknown-tier pixels when Safe Share
  // is active!
  QImage eff_portrait = snap.portrait_image;
  if (eff_spec.safe_share && eff_data.portrait_state == PortraitVisualState::SafeMasked &&
      !snap.portrait_is_server_mask) {
    eff_portrait = QImage();
  }
  if (eff_data.portrait_state == PortraitVisualState::Missing) {
    eff_portrait = QImage();
  }

  const auto [out_w, out_h] = compute_character_sheet_dimensions(eff_data, eff_spec.scale);
  const double lw = static_cast<double>(out_w) / eff_spec.scale;
  const double lh = static_cast<double>(out_h) / eff_spec.scale;

  report(15, QStringLiteral("Allocating %1×%2 character sheet…").arg(out_w).arg(out_h));
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  QImage canvas(out_w, out_h, QImage::Format_ARGB32_Premultiplied);
  if (canvas.isNull()) {
    return fail(QStringLiteral("Failed to allocate %1×%2 image.").arg(out_w).arg(out_h));
  }
  canvas.fill(QColor(20, 13, 10));

  QPainter p(&canvas);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.scale(static_cast<double>(eff_spec.scale), static_cast<double>(eff_spec.scale));

  const double caption_h = 54.0;
  const double body_h = lh - caption_h;

  // Velvet backdrop with subtle warm radial highlight behind the portrait.
  QRadialGradient bg_glow(QPointF(175.0, 175.0), 460.0);
  bg_glow.setColorAt(0.0, QColor(58, 36, 26, 135));
  bg_glow.setColorAt(1.0, QColor(20, 13, 10, 0));
  p.fillRect(QRectF(0.0, 0.0, lw, body_h), bg_glow);

  // Outer antique-gold card frame.
  const QRectF frame(24.0, 22.0, lw - 48.0, body_h - 42.0);
  p.setBrush(QColor(28, 19, 15, 242));
  p.setPen(QPen(QColor(227, 184, 87, 175), 1.8));
  p.drawRoundedRect(frame, 14.0, 14.0);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(QColor(227, 184, 87, 55), 1.0));
  p.drawRoundedRect(frame.adjusted(6.0, 6.0, -6.0, -6.0), 10.0, 10.0);

  report(35, QStringLiteral("Drawing portrait & character header…"));
  if (cancelled()) {
    p.end();
    return fail(QStringLiteral("Export cancelled."));
  }

  // ---- 1. Hero Portrait Disc (220x220 logical px, left) ----
  const double pad = 54.0;
  const double portrait_d = 216.0;
  const QRectF portrait_rect(pad, 52.0, portrait_d, portrait_d);
  const QColor rim_col = confidence_rim_color(eff_data.confidence);
  const Qt::PenStyle rim_st = confidence_pen_style(eff_data.confidence);

  // Soft portrait drop shadow.
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 150));
  p.drawEllipse(portrait_rect.translated(3.0, 5.0));

  QPainterPath clip;
  clip.addEllipse(portrait_rect);

  if (eff_data.portrait_state == PortraitVisualState::Missing) {
    // Anonymous or unportraited character: crisp dotted "?" monogram (Rule 5).
    p.setBrush(QColor(34, 28, 44, 245));
    QPen mp(color_violet(), 3.2, Qt::DotLine);
    p.setPen(mp);
    p.drawEllipse(portrait_rect);

    QFont qf = snap.base_font;
    qf.setBold(true);
    qf.setPixelSize(84);
    p.setFont(qf);
    p.setPen(QColor(226, 218, 242));
    p.drawText(portrait_rect, Qt::AlignCenter,
               QString::fromStdString(eff_data.portrait_initials.empty()
                                          ? "?"
                                          : eff_data.portrait_initials));
  } else if (eff_data.portrait_state == PortraitVisualState::SafeMasked) {
    // Rule 7 Safe Share mask: frosted dark-velvet hatched disc + unmistakable "T0 MASK" badge.
    p.save();
    p.setClipPath(clip);
    if (!eff_portrait.isNull() && snap.portrait_is_server_mask) {
      const QImage cropped = crop_head_portrait(eff_portrait, static_cast<int>(portrait_d * eff_spec.scale));
      p.drawImage(portrait_rect, cropped);
      p.fillRect(portrait_rect, QColor(24, 18, 28, 128));
    } else {
      p.fillRect(portrait_rect, QColor(36, 24, 34, 248));
      p.fillRect(portrait_rect, QBrush(QColor(246, 173, 120, 48), Qt::BDiagPattern));
    }
    p.restore();

    QPen mpen(color_amber(), 3.4, Qt::DashLine);
    mpen.setDashPattern({6.0, 4.0});
    p.setPen(mpen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(portrait_rect);

    QFont mf = snap.base_font;
    mf.setBold(true);
    mf.setPixelSize(26);
    p.setFont(mf);
    p.setPen(QColor(255, 218, 174));
    p.drawText(portrait_rect.adjusted(10, 0, -10, -18), Qt::AlignCenter, QStringLiteral("T0 MASK"));

    QFont sf = snap.base_font;
    sf.setPixelSize(12);
    p.setFont(sf);
    p.setPen(color_muted());
    p.drawText(portrait_rect.adjusted(12, 34, -12, 0), Qt::AlignCenter,
               QStringLiteral("Safe Share active"));
  } else if (!eff_portrait.isNull()) {
    const QImage cropped =
        crop_head_portrait(eff_portrait, static_cast<int>(portrait_d * eff_spec.scale));
    p.save();
    p.setClipPath(clip);
    p.drawImage(portrait_rect, cropped);
    p.restore();

    QPen rpen(rim_col, 3.6, rim_st);
    if (rim_st == Qt::DashLine) rpen.setDashPattern({6.0, 4.0});
    p.setPen(rpen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(portrait_rect);
  } else {
    // Portrait available in index, but image bytes not cached yet -> crisp monogram fallback.
    p.setBrush(QColor(34, 26, 38, 245));
    QPen rpen(rim_col, 3.2, rim_st);
    p.setPen(rpen);
    p.drawEllipse(portrait_rect);
    QFont mf = snap.base_font;
    mf.setBold(true);
    mf.setPixelSize(68);
    p.setFont(mf);
    p.setPen(color_cream());
    p.drawText(portrait_rect, Qt::AlignCenter, QString::fromStdString(eff_data.portrait_initials));
  }

  // Bottom tier badge overlapping lower rim of portrait disc.
  if (!eff_data.portrait_tier_badge.empty()) {
    QFont bf = snap.base_font;
    bf.setBold(true);
    bf.setPixelSize(12);
    const QString btxt = QString::fromStdString(eff_data.portrait_tier_badge);
    const QFontMetrics bfm(bf);
    const double bw = std::max(58.0, bfm.horizontalAdvance(btxt) + 22.0);
    const QRectF brect(portrait_rect.center().x() - bw * 0.5, portrait_rect.bottom() - 16.0, bw,
                       24.0);
    const bool is_mask = (eff_data.portrait_state == PortraitVisualState::SafeMasked);
    p.setBrush(is_mask ? QColor(52, 28, 22, 248) : QColor(22, 16, 26, 244));
    p.setPen(QPen(is_mask ? color_amber() : rim_col, 1.5));
    p.drawRoundedRect(brect, 11.0, 11.0);
    p.setFont(bf);
    p.setPen(is_mask ? QColor(255, 220, 178) : color_cream());
    p.drawText(brect, Qt::AlignCenter, btxt);
  }

  // ---- 2. Header Text & Metadata Chips (right of portrait) ----
  const int meta_x = static_cast<int>(portrait_rect.right() + 34.0);
  const int meta_w = static_cast<int>(frame.right() - 32.0) - meta_x;
  int cy = 54;

  QFont eyebrow_f = snap.base_font;
  eyebrow_f.setBold(true);
  eyebrow_f.setPixelSize(11);
  p.setFont(eyebrow_f);
  p.setPen(color_gold());
  p.drawText(QRect(meta_x, cy, meta_w, 16), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("LORE ATLAS · CHARACTER SHEET"));
  cy += 20;

  QFont name_f = snap.base_font;
  name_f.setBold(true);
  name_f.setPixelSize(34);
  const QFontMetrics nfm(name_f);
  p.setFont(name_f);
  p.setPen(color_cream());
  const QString name_q = nfm.elidedText(QString::fromStdString(eff_data.name), Qt::ElideRight, meta_w);
  p.drawText(QRect(meta_x, cy, meta_w, 44), Qt::AlignLeft | Qt::AlignVCenter, name_q);
  cy += 50;

  // Chip row: Kind, Confidence, optional Squad, and Open Questions (#302).
  QFont chip_f = snap.base_font;
  chip_f.setBold(true);
  chip_f.setPixelSize(12);
  int cx = meta_x;

  cx += draw_pill(p, cx, cy, QString::fromStdString(eff_data.kind_label), chip_f,
                  QColor(240, 184, 255), QColor(44, 30, 47), QColor(141, 88, 163)) +
        10;

  cx += draw_pill(p, cx, cy,
                  QStringLiteral("Confidence: %1").arg(QString::fromStdString(eff_data.confidence)),
                  chip_f, rim_col, QColor(rim_col.red(), rim_col.green(), rim_col.blue(), 34),
                  rim_col, rim_st) +
        10;

  if (eff_data.squad > 0) {
    cx += draw_pill(p, cx, cy, QStringLiteral("Squad %1").arg(eff_data.squad), chip_f,
                    QColor(169, 212, 255), QColor(29, 44, 59), QColor(76, 127, 176)) +
          10;
  }

  const QColor oq_col =
      !eff_data.open_questions_loaded
          ? color_muted()
          : (eff_data.open_questions_count > 0 ? color_amber() : color_emerald());
  const QString oq_text = QString::fromStdString(eff_data.open_questions_summary);
  const int oq_w = QFontMetrics(chip_f).horizontalAdvance(oq_text) + 22;
  if (cx + oq_w > meta_x + meta_w) {
    cy += 34;
    cx = meta_x;
  }
  draw_pill(p, cx, cy, oq_text, chip_f, oq_col,
            QColor(oq_col.red(), oq_col.green(), oq_col.blue(), 30), oq_col);
  cy += 40;

  if (!eff_data.aliases.empty()) {
    QStringList al;
    for (const auto& a : eff_data.aliases) al << QString::fromStdString(a);
    QFont af = snap.base_font;
    af.setPixelSize(13);
    p.setFont(af);
    p.setPen(color_muted());
    p.drawText(QRect(meta_x, cy, meta_w, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Aliases: %1").arg(al.join(QStringLiteral(", "))));
    cy += 24;
  }

  // Clean bio quote.
  QFont bio_f = snap.base_font;
  bio_f.setPixelSize(14);
  p.setFont(bio_f);
  p.setPen(QColor(226, 214, 200));
  const int bio_max_h = std::max(44, static_cast<int>(portrait_rect.bottom()) - cy + 16);
  p.drawText(QRect(meta_x, cy, meta_w, bio_max_h), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
             QString::fromStdString(eff_data.bio_quote));

  // Divider below hero header.
  int sec_y = static_cast<int>(portrait_rect.bottom() + 34.0);
  const int sec_x = static_cast<int>(pad);
  const int sec_w = static_cast<int>(lw - pad * 2.0);

  auto draw_section_header = [&](const QString& title) {
    QFont shf = snap.base_font;
    shf.setBold(true);
    shf.setPixelSize(12);
    p.setFont(shf);
    p.setPen(color_gold());
    p.drawText(QRect(sec_x, sec_y, sec_w, 20), Qt::AlignLeft | Qt::AlignVCenter, title);
    p.setPen(QPen(QColor(227, 184, 87, 85), 1.0));
    p.drawLine(sec_x, sec_y + 23, sec_x + sec_w, sec_y + 23);
    sec_y += 32;
  };

  // ---- 3. Home Pin & Linked Regions ----
  report(55, QStringLiteral("Drawing home pin & linked regions…"));
  draw_section_header(QStringLiteral("HOME PIN & LINKED REGIONS (%1)").arg(eff_data.home_pins.size()));
  QFont row_f = snap.base_font;
  row_f.setPixelSize(14);
  QFont small_f = snap.base_font;
  small_f.setPixelSize(12);

  if (eff_data.home_pins.empty()) {
    p.setFont(row_f);
    p.setPen(color_muted());
    p.drawText(QRect(sec_x + 4, sec_y, sec_w - 8, 28), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Home Pin: ? (open lore question — no map pin linked)"));
    sec_y += 34;
  } else {
    const int show_pins = std::min<int>(static_cast<int>(eff_data.home_pins.size()), 4);
    for (int i = 0; i < show_pins; ++i) {
      const auto& hp = eff_data.home_pins[static_cast<std::size_t>(i)];
      const QRectF rbox(sec_x, sec_y, sec_w, 30.0);
      p.setBrush(QColor(36, 25, 19, 232));
      p.setPen(QPen(QColor(92, 66, 48), 1.0));
      p.drawRoundedRect(rbox, 6.0, 6.0);

      QFont bold_r = row_f;
      bold_r.setBold(true);
      p.setFont(bold_r);
      p.setPen(color_cream());
      const QString prefix = (i == 0) ? QStringLiteral("★ ") : QStringLiteral("• ");
      p.drawText(rbox.adjusted(12, 0, -240, 0), Qt::AlignLeft | Qt::AlignVCenter,
                 prefix + QString::fromStdString(hp.region_title));

      p.setFont(small_f);
      p.setPen(color_amber());
      p.drawText(rbox.adjusted(sec_w - 230, 0, -12, 0), Qt::AlignRight | Qt::AlignVCenter,
                 QStringLiteral("[%1]  ·  %2")
                     .arg(QString::fromStdString(hp.role), QString::fromStdString(hp.confidence)));
      sec_y += 34;
    }
  }
  sec_y += 18;

  // ---- 4. §7 Relationships with drawn edge styles ----
  report(72, QStringLiteral("Drawing §7 relationships…"));
  if (cancelled()) {
    p.end();
    return fail(QStringLiteral("Export cancelled."));
  }
  draw_section_header(
      QStringLiteral("§7 RELATIONSHIPS (%1)").arg(eff_data.relationships.size()));

  if (eff_data.relationships.empty()) {
    p.setFont(row_f);
    p.setPen(color_muted());
    p.drawText(QRect(sec_x + 4, sec_y, sec_w - 8, 30), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("No §7 relationships recorded in lore index."));
    sec_y += 40;
  } else {
    const int max_rels = 14;
    const int show_rels = std::min<int>(static_cast<int>(eff_data.relationships.size()), max_rels);
    for (int i = 0; i < show_rels; ++i) {
      const auto& rel = eff_data.relationships[static_cast<std::size_t>(i)];
      const QRectF rbox(sec_x, sec_y, sec_w, 38.0);
      p.setBrush(QColor(34, 23, 18, 234));
      p.setPen(QPen(QColor(82, 58, 42), 1.0));
      p.drawRoundedRect(rbox, 7.0, 7.0);

      // Drawn vector edge-style glyph.
      draw_edge_style_glyph(p, QRectF(rbox.left() + 10.0, rbox.top() + 5.0, 48.0, 28.0), rel);

      // Peer name.
      QFont peer_f = row_f;
      peer_f.setBold(true);
      const QFontMetrics pfm(peer_f);
      const QString peer_q = QString::fromStdString(rel.peer_name);
      const int peer_w = std::min(260, pfm.horizontalAdvance(peer_q) + 10);
      p.setFont(peer_f);
      p.setPen(color_cream());
      p.drawText(QRectF(rbox.left() + 68.0, rbox.top(), peer_w, rbox.height()),
                 Qt::AlignLeft | Qt::AlignVCenter,
                 pfm.elidedText(peer_q, Qt::ElideRight, peer_w));

      // Edge style tag pill.
      QColor st_col = color_gold();
      if (rel.style == "dashed") st_col = color_amber();
      else if (rel.style == "bidirectional") st_col = color_emerald();
      else if (rel.style == "undirected") st_col = color_violet();

      QFont st_f = small_f;
      st_f.setBold(true);
      const QString st_txt = QString::fromStdString(rel.style_label);
      const int st_w = QFontMetrics(st_f).horizontalAdvance(st_txt) + 16;
      const QRectF st_rect(rbox.left() + 76.0 + peer_w, rbox.top() + 8.0, st_w, 22.0);
      p.setBrush(QColor(st_col.red(), st_col.green(), st_col.blue(), 28));
      p.setPen(QPen(st_col, 1.0, rel.style == "dashed" ? Qt::DashLine : Qt::SolidLine));
      p.drawRoundedRect(st_rect, 5.0, 5.0);
      p.setFont(st_f);
      p.setPen(st_col);
      p.drawText(st_rect, Qt::AlignCenter, st_txt);

      // Relationship label (Rule 4 mechanics-stripped unless Show GDD ON).
      const double lbl_x = st_rect.right() + 14.0;
      const double lbl_w = std::max(40.0, rbox.right() - 12.0 - lbl_x);
      if (!rel.label.empty()) {
        p.setFont(small_f);
        p.setPen(QColor(216, 200, 184));
        const QFontMetrics lfm(small_f);
        p.drawText(QRectF(lbl_x, rbox.top(), lbl_w, rbox.height()),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   lfm.elidedText(QString::fromStdString(rel.label), Qt::ElideRight,
                                  static_cast<int>(lbl_w)));
      }
      sec_y += 44;
    }
    if (static_cast<int>(eff_data.relationships.size()) > max_rels) {
      p.setFont(small_f);
      p.setPen(color_muted());
      p.drawText(QRect(sec_x + 4, sec_y, sec_w - 8, 22), Qt::AlignLeft | Qt::AlignVCenter,
                 QStringLiteral("+%1 more §7 relationships in Atlas")
                     .arg(static_cast<int>(eff_data.relationships.size()) - max_rels));
      sec_y += 26;
    }
  }
  sec_y += 18;

  // ---- 5. Source Citations (Read-Only) ----
  report(86, QStringLiteral("Drawing source citations…"));
  draw_section_header(QStringLiteral("SOURCE CITATIONS (READ-ONLY)"));
  QFont mono_f = snap.base_font;
  mono_f.setFamily(QStringLiteral("monospace"));
  mono_f.setPixelSize(12);
  const QFontMetrics mfm(mono_f);
  p.setFont(mono_f);
  p.setPen(color_muted());
  const int show_src = std::min<int>(static_cast<int>(eff_data.source_citations.size()), 6);
  for (int i = 0; i < show_src; ++i) {
    const QString sline =
        mfm.elidedText(QString::fromStdString(eff_data.source_citations[static_cast<std::size_t>(i)]),
                       Qt::ElideRight, sec_w - 8);
    p.drawText(QRect(sec_x + 4, sec_y, sec_w - 8, 22), Qt::AlignLeft | Qt::AlignVCenter, sline);
    sec_y += 26;
  }

  // ---- 6. Mandatory Footer Caption Bar ("INTERNAL ONLY") ----
  report(94, QStringLiteral("Drawing caption bar…"));
  const CharacterSheetCaption cap = format_character_sheet_caption(eff_data, eff_spec, out_w, out_h);
  paint_sheet_caption_bar(p, QRectF(0.0, body_h, lw, caption_h), cap, snap.base_font,
                          eff_spec.safe_share);

  p.end();
  report(100, QStringLiteral("Character sheet rendered."));
  return canvas;
}

// ---------------------------------------------------------------------------
// Off-UI-thread AtlasCharacterSheetExporter
// ---------------------------------------------------------------------------

}  // namespace rp::dashboard::atlas_shell
