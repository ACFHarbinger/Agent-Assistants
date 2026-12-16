#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::paint_hover_card(QPainter& p, const LaidOutItem& item) {
  QString title = QString::fromStdString(item.label);
  QString blurb;
  QString source_line;
  std::vector<CharacterLink> cast_links;
  PlacementConfidence pc = item.placement_confidence;
  CoordConfidence cc = item.coord_confidence;

  if (item.is_cluster) {
    QStringList names;
    for (const auto& mid : item.member_ids) {
      if (const MapPin* mp = model_.find_pin(mid)) {
        names << QString("• %1 [%2 / %3]")
                     .arg(QString::fromStdString(mp->title),
                          QString::fromStdString(placement_confidence_label(mp->placement_confidence)),
                          QString::fromStdString(coord_confidence_label(mp->coord_confidence)));
        for (const auto& c : mp->characters) {
          cast_links.push_back(c);
        }
      }
    }
    blurb = names.join("\n");
    source_line = "Click cluster to list members · Double-click to zoom in";
  } else if (const MapPin* pin = model_.find_pin(item.id)) {
    title = QString::fromStdString(pin->title);
    blurb = clean_display_blurb(pin->description);
    cast_links = pin->characters;
    pc = pin->placement_confidence;
    cc = pin->coord_confidence;
    if (!pin->source.empty()) {
      source_line = "Source: " + QString::fromStdString(pin->source);
    }
  } else {
    return;
  }

  // Deduplicate cast_links by id while preserving order.
  std::vector<CharacterLink> unique_cast;
  std::set<std::string> seen_ids;
  for (const auto& c : cast_links) {
    if (seen_ids.insert(c.id).second) unique_cast.push_back(c);
  }

  const int card_w = std::min(364, std::max(260, width() - 28));
  const int inner_w = card_w - 24;

  QFont title_f = font();
  title_f.setBold(true);
  title_f.setPointSizeF(std::max(10.0, title_f.pointSizeF() + 0.6));
  QFont body_f = font();
  body_f.setPointSizeF(std::max(8.5, body_f.pointSizeF() - 0.4));
  QFont meta_f = font();
  meta_f.setPointSizeF(std::max(7.8, meta_f.pointSizeF() - 1.1));

  const QFontMetrics title_fm(title_f);
  const QFontMetrics body_fm(body_f);
  const QFontMetrics meta_fm(meta_f);

  const int title_h = title_fm.boundingRect(0, 0, inner_w, 60, Qt::TextWordWrap, title).height();
  const int chips_h = 20;
  const int portrait_strip_h = unique_cast.empty() ? 0 : 78;
  const int blurb_h =
      blurb.isEmpty() ? 0
                      : std::min(144, body_fm.boundingRect(0, 0, inner_w, 240, Qt::TextWordWrap, blurb).height());
  QString change_hdr;
  QString change_subj;
  int change_box_h = 0;
  if (changed_since_enabled_) {
    if (const ChangeHighlightInfo* chi = change_highlights_.find_item(item)) {
      change_hdr = QString::fromStdString(format_change_hover_header(*chi));
      change_subj = QString::fromStdString(format_change_hover_subject(*chi, 110));
      last_hover_change_text_ = change_hdr + "\n" + change_subj;
      const int ch_hdr_h =
          meta_fm.boundingRect(0, 0, inner_w - 14, 32, Qt::TextWordWrap, change_hdr).height();
      const int ch_subj_h =
          meta_fm.boundingRect(0, 0, inner_w - 14, 54, Qt::TextWordWrap, change_subj).height();
      change_box_h = 8 + ch_hdr_h + 2 + ch_subj_h + 6;
    }
  }
  const int src_h =
      source_line.isEmpty()
          ? 0
          : std::min(40, meta_fm.boundingRect(0, 0, inner_w, 80, Qt::TextWordWrap, source_line).height()) + 6;

  const int card_h = 12 + title_h + 6 + chips_h +
                     (portrait_strip_h > 0 ? portrait_strip_h + 8 : 0) +
                     (change_box_h > 0 ? change_box_h + 8 : 0) +
                     (blurb_h > 0 ? blurb_h + 8 : 0) + src_h + 10;

  const QPointF center = animated_item_pos(item);
  int x = static_cast<int>(std::llround(center.x() + item.marker_rect.w * 0.5 + 16.0));
  int y = static_cast<int>(std::llround(center.y() - card_h * 0.35));
  if (x + card_w > width() - 12) {
    x = static_cast<int>(std::llround(center.x() - item.marker_rect.w * 0.5 - 16.0)) - card_w;
  }
  x = std::clamp(x, 12, std::max(12, width() - card_w - 12));
  y = std::clamp(y, 12, std::max(12, height() - card_h - 12));

  // U0 §2: 120 ms OutCubic opacity 0->1 and Y +4->0 px rise.
  const double prog = animations_enabled_ ? std::clamp(hover_anim_progress_, 0.0, 1.0) : 1.0;
  const int y_rise = static_cast<int>(std::llround((1.0 - prog) * 4.0));
  const QRect card(x, y + y_rise, card_w, card_h);
  hover_card_visible_ = true;
  hover_card_rect_ = card;

  p.save();
  p.setOpacity(std::max(0.05, prog));

  // Drop shadow.
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 145));
  p.drawRoundedRect(card.translated(3, 5), 9, 9);

  const bool inferred = (pc == PlacementConfidence::Inferred);
  p.setBrush(color_panel_bg());
  QPen rim(inferred ? color_inferred_rim() : color_overseer_fill(), 1.6,
           inferred ? Qt::DashLine : Qt::SolidLine);
  p.setPen(rim);
  p.drawRoundedRect(card, 9, 9);

  int cy = card.top() + 10;
  p.setFont(title_f);
  p.setPen(color_panel_text());
  p.drawText(QRect(card.left() + 12, cy, inner_w, title_h + 4), Qt::TextWordWrap, title);
  cy += title_h + 6;

  // Split Placement & Coords confidence pill badges (Roadmap Rule 3).
  auto draw_chip = [&](int cx, const QString& txt, const QColor& col, Qt::PenStyle ps) -> int {
    p.setFont(meta_f);
    const int w = meta_fm.horizontalAdvance(txt) + 14;
    const QRectF r(cx, cy, w, 18);
    p.setBrush(QColor(col.red(), col.green(), col.blue(), 32));
    QPen cp(col, 1.1, ps);
    if (ps == Qt::DashLine) cp.setDashPattern({3.0, 2.0});
    p.setPen(cp);
    p.drawRoundedRect(r, 4.0, 4.0);
    p.setPen(col);
    p.drawText(r, Qt::AlignCenter, txt);
    return w;
  };

  const QString p_txt = "Placement: " + QString::fromStdString(placement_confidence_label(pc));
  const QColor p_col = (pc == PlacementConfidence::Inferred)
                           ? color_inferred_rim()
                           : (pc == PlacementConfidence::Open ? color_open_fill()
                                                              : color_overseer_fill());
  const Qt::PenStyle p_st = (pc == PlacementConfidence::Overseer) ? Qt::SolidLine : Qt::DashLine;
  const int pw_chip = draw_chip(card.left() + 12, p_txt, p_col, p_st);

  const QString c_txt = "Coords: " + QString::fromStdString(coord_confidence_label(cc));
  const QColor c_col = (cc == CoordConfidence::Drafted)
                           ? color_draft_ring()
                           : (cc == CoordConfidence::Unknown ? color_open_fill()
                                                             : color_overseer_fill());
  const Qt::PenStyle c_st = (cc == CoordConfidence::OverseerReviewed) ? Qt::SolidLine : Qt::DashLine;
  draw_chip(card.left() + 18 + pw_chip, c_txt, c_col, c_st);
  cy += chips_h + 6;

  // U4 Portrait Strip: up to 4 36x36 px linked cast portraits (+N overflow).
  if (!unique_cast.empty()) {
    p.setFont(meta_f);
    p.setPen(color_panel_muted());
    p.drawText(card.left() + 12, cy + 10, QString("LINKED CAST (%1)").arg(unique_cast.size()));
    cy += 15;

    const int max_show = 4;
    const int shown = std::min(max_show, static_cast<int>(unique_cast.size()));
    const int overflow = static_cast<int>(unique_cast.size()) - shown;
    const int slot_count = shown + (overflow > 0 ? 1 : 0);
    const int col_w = inner_w / std::max(1, slot_count);

    for (int i = 0; i < shown; ++i) {
      const auto& link = unique_cast[static_cast<std::size_t>(i)];
      const MapCharacterInfo* ch = model_.find_character(link.id);
      const int sx = card.left() + 12 + i * col_w;
      const QRectF disc(sx + (col_w - 36) / 2, cy, 36.0, 36.0);
      paint_portrait_disc(p, disc, link.id, 1.8, /*show_mini_badge=*/true);

      p.setFont(meta_f);
      p.setPen(color_panel_text());
      const QString cname =
          ch && !ch->name.empty() ? QString::fromStdString(ch->name) : QString::fromStdString(link.id);
      const QString short_name = meta_fm.elidedText(cname, Qt::ElideRight, col_w - 4);
      p.drawText(QRect(sx, cy + 39, col_w, 13), Qt::AlignCenter, short_name);

      p.setPen(link.role.empty() ? color_open_fill() : color_panel_muted());
      const QString role_txt = link.role.empty() ? QString("?") : QString::fromStdString(link.role);
      p.drawText(QRect(sx, cy + 52, col_w, 14), Qt::AlignCenter,
                 meta_fm.elidedText(role_txt, Qt::ElideRight, col_w - 4));
    }

    if (overflow > 0) {
      const int sx = card.left() + 12 + shown * col_w;
      const QRectF ov(sx + (col_w - 32) / 2, cy + 2, 32.0, 32.0);
      p.setBrush(QColor(34, 28, 46, 235));
      p.setPen(QPen(color_overseer_fill(), 1.4));
      p.drawEllipse(ov);
      p.setFont(body_f);
      p.setPen(color_overseer_fill());
      p.drawText(ov, Qt::AlignCenter, QString("+%1").arg(overflow));
    }
    cy += portrait_strip_h - 15 + 8;
  }

  if (change_box_h > 0) {
    const QRect cbox(card.left() + 12, cy, inner_w, change_box_h);
    p.setBrush(QColor(22, 46, 38, 224));
    p.setPen(QPen(color_changed_ring(), 1.1));
    p.drawRoundedRect(cbox, 5.0, 5.0);
    QFont ch_hdr_f = meta_f;
    ch_hdr_f.setBold(true);
    p.setFont(ch_hdr_f);
    p.setPen(color_changed_ring());
    const int ch_hdr_h =
        meta_fm.boundingRect(0, 0, inner_w - 14, 32, Qt::TextWordWrap, change_hdr).height();
    p.drawText(QRect(cbox.left() + 7, cbox.top() + 4, inner_w - 14, ch_hdr_h + 2),
               Qt::TextWordWrap, change_hdr);
    p.setFont(meta_f);
    p.setPen(color_panel_text());
    p.drawText(QRect(cbox.left() + 7, cbox.top() + 4 + ch_hdr_h + 2, inner_w - 14,
                     change_box_h - ch_hdr_h - 8),
               Qt::TextWordWrap, change_subj);
    cy += change_box_h + 8;
  }

  if (blurb_h > 0) {
    p.setFont(body_f);
    p.setPen(color_panel_text());
    p.drawText(QRect(card.left() + 12, cy, inner_w, blurb_h + 4), Qt::TextWordWrap, blurb);
    cy += blurb_h + 8;
  }

  if (src_h > 0) {
    p.setFont(meta_f);
    p.setPen(color_panel_muted());
    p.drawText(QRect(card.left() + 12, cy, inner_w, src_h), Qt::TextWordWrap, source_line);
  }
  p.restore();
}

void AtlasMapWidget::paint_building_hover_card(QPainter& p, const LaidOutBuilding& bldg) {
  const bool is_inferred = (bldg.placement_confidence == PlacementConfidence::Inferred);
  const bool is_open = (bldg.placement_confidence == PlacementConfidence::Open);
  QString title = QString::fromStdString(bldg.title);
  if (is_inferred) title = "~ " + title;
  else if (is_open) title = "? " + title;

  const QString kind_label = QString::fromStdString(building_kind_label(bldg.kind));
  const QString subtitle =
      QString("%1 · %2").arg(kind_label, QString::fromStdString(bldg.region_title));
  const QString key = building_cache_key(bldg.region_id, bldg.building_id);
  const bool has_sprite = bldg.sprite_allowed && building_sprite_cache_.contains(key);
  const QString action_hint =
      has_sprite
          ? QString("Sprite linked · Click to open in 3D Building Viewer ↗")
          : QString("Type icon (%1) · Click to open in 3D Building Viewer ↗")
                .arg(bldg.kind == BuildingKind::Unknown
                         ? QString("?")
                         : QString::fromStdString(building_kind_id(bldg.kind)));
  const QString source_line =
      bldg.source.empty() ? QString() : ("Source: " + QString::fromStdString(bldg.source));

  const int card_w = std::min(340, std::max(248, width() - 28));
  const int inner_w = card_w - 24;

  QFont title_f = font();
  title_f.setBold(true);
  title_f.setPointSizeF(std::max(10.0, title_f.pointSizeF() + 0.4));
  QFont sub_f = font();
  sub_f.setPointSizeF(std::max(8.2, sub_f.pointSizeF() - 0.6));
  QFont meta_f = font();
  meta_f.setPointSizeF(std::max(7.8, meta_f.pointSizeF() - 1.1));

  const QFontMetrics title_fm(title_f);
  const QFontMetrics sub_fm(sub_f);
  const QFontMetrics meta_fm(meta_f);

  const int title_h = title_fm.boundingRect(0, 0, inner_w, 48, Qt::TextWordWrap, title).height();
  const int sub_h = sub_fm.boundingRect(0, 0, inner_w, 32, Qt::TextWordWrap, subtitle).height();
  const int chips_h = 20;
  const int hint_h =
      meta_fm.boundingRect(0, 0, inner_w, 44, Qt::TextWordWrap, action_hint).height() + 2;
  QString change_hdr;
  QString change_subj;
  int change_box_h = 0;
  if (changed_since_enabled_) {
    if (const ChangeHighlightInfo* chi =
            change_highlights_.find_building(bldg.region_id, bldg.building_id)) {
      change_hdr = QString::fromStdString(format_change_hover_header(*chi));
      change_subj = QString::fromStdString(format_change_hover_subject(*chi, 110));
      last_hover_change_text_ = change_hdr + "\n" + change_subj;
      const int ch_hdr_h =
          meta_fm.boundingRect(0, 0, inner_w - 14, 32, Qt::TextWordWrap, change_hdr).height();
      const int ch_subj_h =
          meta_fm.boundingRect(0, 0, inner_w - 14, 54, Qt::TextWordWrap, change_subj).height();
      change_box_h = 8 + ch_hdr_h + 2 + ch_subj_h + 6;
    }
  }
  const int src_h =
      source_line.isEmpty()
          ? 0
          : std::min(84, meta_fm.boundingRect(0, 0, inner_w, 120, Qt::TextWordWrap, source_line).height()) +
                6;

  const int card_h = 10 + title_h + 2 + sub_h + 6 + chips_h +
                     (change_box_h > 0 ? change_box_h + 6 : 0) + 6 + hint_h + src_h + 10;

  int x = static_cast<int>(std::llround(bldg.sx + bldg.rect.w * 0.5 + 14.0));
  int y = static_cast<int>(std::llround(bldg.sy - card_h * 0.40));
  if (x + card_w > width() - 12) {
    x = static_cast<int>(std::llround(bldg.sx - bldg.rect.w * 0.5 - 14.0)) - card_w;
  }
  x = std::clamp(x, 12, std::max(12, width() - card_w - 12));
  y = std::clamp(y, 12, std::max(12, height() - card_h - 12));

  const double prog = animations_enabled_ ? std::clamp(hover_anim_progress_, 0.0, 1.0) : 1.0;
  const int y_rise = static_cast<int>(std::llround((1.0 - prog) * 4.0));
  const QRect card(x, y + y_rise, card_w, card_h);
  hover_card_visible_ = true;
  hover_card_rect_ = card;

  p.save();
  p.setOpacity(std::max(0.05, prog));

  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 145));
  p.drawRoundedRect(card.translated(3, 5), 9, 9);

  const bool drafted = (bldg.coord_confidence == CoordConfidence::Drafted);
  QColor rim_col = color_overseer_fill();
  Qt::PenStyle rim_style = Qt::SolidLine;
  if (is_inferred) {
    rim_col = color_inferred_rim();
    rim_style = Qt::DashLine;
  } else if (drafted) {
    rim_col = color_draft_ring();
    rim_style = Qt::DashLine;
  }
  p.setBrush(color_panel_bg());
  QPen rim(rim_col, 1.5, rim_style);
  if (rim_style == Qt::DashLine) rim.setDashPattern({4.0, 3.0});
  p.setPen(rim);
  p.drawRoundedRect(card, 9, 9);

  int cy = card.top() + 10;
  p.setFont(title_f);
  p.setPen(color_panel_text());
  p.drawText(QRect(card.left() + 12, cy, inner_w, title_h + 4), Qt::TextWordWrap, title);
  cy += title_h + 2;

  p.setFont(sub_f);
  p.setPen(color_overseer_fill());
  p.drawText(QRect(card.left() + 12, cy, inner_w, sub_h + 2), Qt::TextWordWrap, subtitle);
  cy += sub_h + 6;

  auto draw_chip = [&](int cx, const QString& txt, const QColor& col, Qt::PenStyle ps) -> int {
    p.setFont(meta_f);
    const int w = meta_fm.horizontalAdvance(txt) + 14;
    const QRectF r(cx, cy, w, 18);
    p.setBrush(QColor(col.red(), col.green(), col.blue(), 32));
    QPen cp(col, 1.1, ps);
    if (ps == Qt::DashLine) cp.setDashPattern({3.0, 2.0});
    p.setPen(cp);
    p.drawRoundedRect(r, 4.0, 4.0);
    p.setPen(col);
    p.drawText(r, Qt::AlignCenter, txt);
    return w;
  };

  const QString p_txt =
      "Placement: " + QString::fromStdString(placement_confidence_label(bldg.placement_confidence));
  const QColor p_col = is_inferred ? color_inferred_rim()
                                   : (is_open ? color_open_fill() : color_overseer_fill());
  const Qt::PenStyle p_st =
      (bldg.placement_confidence == PlacementConfidence::Overseer) ? Qt::SolidLine : Qt::DashLine;
  const int pw_chip = draw_chip(card.left() + 12, p_txt, p_col, p_st);

  const QString c_txt =
      "Coords: " + QString::fromStdString(coord_confidence_label(bldg.coord_confidence));
  const QColor c_col = drafted ? color_draft_ring()
                               : (bldg.coord_confidence == CoordConfidence::Unknown
                                      ? color_open_fill()
                                      : color_overseer_fill());
  const Qt::PenStyle c_st = (bldg.coord_confidence == CoordConfidence::OverseerReviewed)
                                ? Qt::SolidLine
                                : Qt::DashLine;
  draw_chip(card.left() + 18 + pw_chip, c_txt, c_col, c_st);
  cy += chips_h + 6;

  if (change_box_h > 0) {
    const QRect cbox(card.left() + 12, cy, inner_w, change_box_h);
    p.setBrush(QColor(22, 46, 38, 224));
    p.setPen(QPen(color_changed_ring(), 1.1));
    p.drawRoundedRect(cbox, 5.0, 5.0);
    QFont ch_hdr_f = meta_f;
    ch_hdr_f.setBold(true);
    p.setFont(ch_hdr_f);
    p.setPen(color_changed_ring());
    const int ch_hdr_h =
        meta_fm.boundingRect(0, 0, inner_w - 14, 32, Qt::TextWordWrap, change_hdr).height();
    p.drawText(QRect(cbox.left() + 7, cbox.top() + 4, inner_w - 14, ch_hdr_h + 2),
               Qt::TextWordWrap, change_hdr);
    p.setFont(meta_f);
    p.setPen(color_panel_text());
    p.drawText(QRect(cbox.left() + 7, cbox.top() + 4 + ch_hdr_h + 2, inner_w - 14,
                     change_box_h - ch_hdr_h - 8),
               Qt::TextWordWrap, change_subj);
    cy += change_box_h + 6;
  }

  p.setFont(meta_f);
  p.setPen(QColor(227, 198, 128));
  p.drawText(QRect(card.left() + 12, cy, inner_w, hint_h + 2), Qt::TextWordWrap, action_hint);
  cy += hint_h + 4;

  if (src_h > 0) {
    p.setPen(color_panel_muted());
    p.drawText(QRect(card.left() + 12, cy, inner_w, src_h), Qt::TextWordWrap, source_line);
  }
  p.restore();
}

}  // namespace rp::dashboard::atlas
