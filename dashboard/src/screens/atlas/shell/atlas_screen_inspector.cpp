#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::refresh_inspector(bool animate_crossfade) {
  sync_changes_panel_selection();
  clear_layout(links_layout_);
  clear_layout(edges_layout_);
  clear_layout(buildings_list_layout_);
  if (show_in_cast_btn_) show_in_cast_btn_->hide();

  const bool can_enter_street_view =
      (selection_kind_ == SelectionKind::Region && !selected_id_.isEmpty() &&
       find_region(index_, selected_id_.toStdString()) != nullptr);
  if (enter_street_view_btn_) {
    enter_street_view_btn_->setVisible(can_enter_street_view);
#ifdef RP_ATLAS_HAS_SCENE_VIEW
    enter_street_view_btn_->setEnabled(can_enter_street_view);
#else
    enter_street_view_btn_->setEnabled(false);
#endif
  }
  if (tools_street_view_act_) {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
    tools_street_view_act_->setEnabled(can_enter_street_view);
#else
    tools_street_view_act_->setEnabled(false);
#endif
  }

  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    hero_avatar_->hide();
    title_label_->setText(QStringLiteral("Select a pin or character"));
    kind_chip_->hide();
    primary_conf_chip_->hide();
    secondary_conf_chip_->hide();
    deeplink_btn_->hide();
    if (inspector_open_questions_btn_) inspector_open_questions_btn_->hide();
    description_label_->setText(QStringLiteral(
        "Click any pin on the map, browse Directory / Open Gaps, or press Ctrl+K to jump to a pin or character."));
    buildings_group_->hide();
    links_group_->hide();
    edges_group_->hide();
    mechanics_group_->hide();
    source_group_->hide();
    open_review_btn_->hide();
    if (export_char_sheet_btn_) export_char_sheet_btn_->hide();
    refresh_completeness_card();
    refresh_mentions_section();
    return;
  }

  deeplink_btn_->setText(active_deep_link());
  deeplink_btn_->show();
  refresh_inspector_open_questions_row();
  refresh_completeness_card();

  if (selection_kind_ == SelectionKind::Region) {
    const auto* r = find_region(index_, selected_id_.toStdString());
    if (!r) return;
    bind_region_medallion(hero_avatar_, *r);
    hero_avatar_->show();

    title_label_->setText(QString::fromStdString(r->title));
    kind_chip_->setText(QStringLiteral("Region"));
    kind_chip_->setStyleSheet(chip_style("#262038", "#d2c4ff", "#6e5aa8"));
    kind_chip_->show();

    primary_conf_chip_->setText(
        QStringLiteral("Placement: %1")
            .arg(QString::fromStdString(display_confidence(r->placement_confidence))));
    primary_conf_chip_->setStyleSheet(confidence_chip_style(r->placement_confidence));
    primary_conf_chip_->show();

    secondary_conf_chip_->setText(
        QStringLiteral("Coords: %1")
            .arg(QString::fromStdString(display_coord_confidence(r->coord_confidence))));
    secondary_conf_chip_->setStyleSheet(confidence_chip_style(r->coord_confidence));
    secondary_conf_chip_->show();

    description_label_->setText(
        r->description.empty()
            ? QStringLiteral("? (no description recorded in lore docs)")
            : QString::fromStdString(clean_lore_prose_for_display(r->description)));

    // Populate clickable building pills for this region so each building's inspector &
    // "Last changed" provenance is directly reachable alongside Inspect 3D.
    if (!r->buildings.empty() && buildings_list_layout_) {
      for (const auto& b : r->buildings) {
        const QString bkind = b.kind.empty() ? QStringLiteral("?") : QString::fromStdString(b.kind);
        auto* bbtn = new QPushButton(
            QStringLiteral("%1  [%2]").arg(QString::fromStdString(b.title), bkind),
            buildings_group_);
        bbtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        bbtn->setCursor(Qt::PointingHandCursor);
        bbtn->setStyleSheet(
            "QPushButton { text-align: left; padding: 5px 9px; background: #1c272b; "
            "color: #d8f1f7; border: 1px solid #3f6d78; border-radius: 6px; font-size: 11px; }"
            "QPushButton:hover { background: #263940; border-color: #e5b254; }");
        const QString rid_q = QString::fromStdString(r->id);
        const QString bid_q = QString::fromStdString(b.id);
        connect(bbtn, &QPushButton::clicked, this,
                [this, rid_q, bid_q]() { select_building(rid_q, bid_q, false); });
        buildings_list_layout_->addWidget(bbtn);
      }
    }
    buildings_group_->show();
    open_review_btn_->hide();
    if (export_char_sheet_btn_) export_char_sheet_btn_->hide();

    // Linked characters with 36 px circular portraits & wrapped layout (no truncation!).
    links_group_->setTitle(QStringLiteral("Linked Characters (%1)").arg(r->characters.size()));
    if (r->characters.empty()) {
      links_layout_->addWidget(new QLabel(QStringLiteral("No linked characters recorded."), links_group_));
    } else {
      for (const auto& cl : r->characters) {
        const auto* ch = find_character(index_, cl.character_id);
        const QString cname =
            ch ? QString::fromStdString(ch->name) : QString::fromStdString(cl.character_id);
        const QString role = QString::fromStdString(display_role(cl.role));
        const QString conf = QString::fromStdString(display_confidence(cl.confidence));

        auto* row_frame = new ClickableCardFrame(links_group_);
        row_frame->setToolTip(QString::fromStdString(format_source_summary(cl.source)));
        row_frame->setStyleSheet(
            "ClickableCardFrame { background: #241913; border: 1px solid #4d3627; border-radius: 7px; }"
            "ClickableCardFrame:hover { background: #32221a; border-color: #e5b254; }");
        auto* row_lay = new QHBoxLayout(row_frame);
        row_lay->setContentsMargins(8, 6, 8, 6);
        row_lay->setSpacing(8);

        auto* av = new AtlasAvatarWidget(36, row_frame);
        if (ch) {
          bind_character_avatar(av, *ch, QStringLiteral("thumb"));
        } else {
          av->set_character_visual(QStringLiteral("?"), PortraitVisualState::Missing,
                                   QStringLiteral("?"), QColor("#9e9084"), true);
        }
        row_lay->addWidget(av, 0, Qt::AlignVCenter);

        auto* text_col = new QVBoxLayout();
        text_col->setContentsMargins(0, 0, 0, 0);
        text_col->setSpacing(1);
        auto* name_lbl = new QLabel(cname, row_frame);
        name_lbl->setWordWrap(true);
        name_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        name_lbl->setStyleSheet(
            "QLabel { background: transparent; border: none; color: #f2e6d6; font-weight: bold; }");
        auto* sub_lbl = new QLabel(QStringLiteral("%1 · %2").arg(role, conf), row_frame);
        sub_lbl->setWordWrap(true);
        sub_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        sub_lbl->setStyleSheet(
            "QLabel { background: transparent; border: none; color: #b8a391; font-size: 11px; }");
        text_col->addWidget(name_lbl);
        text_col->addWidget(sub_lbl);
        row_lay->addLayout(text_col, 1);

        const QString cid = QString::fromStdString(cl.character_id);
        connect(row_frame, &ClickableCardFrame::clicked, this,
                [this, cid]() { select_character(cid, true); });
        links_layout_->addWidget(row_frame);
      }
    }
    links_group_->show();

    // §7 edges touching linked characters.
    QSet<QString> seen_edges;
    int edge_count = 0;
    for (const auto& cl : r->characters) {
      for (const auto* e : edges_for_entity(index_, cl.character_id)) {
        const QString ek = QString::fromStdString(e->id + e->from + e->to);
        if (seen_edges.contains(ek)) continue;
        seen_edges.insert(ek);
        const auto* from_c = find_character(index_, e->from);
        const auto* to_c = find_character(index_, e->to);
        const QString shown = edge_text(e->label);
        const QString txt = QStringLiteral("%1 → %2%3 [%4]")
                                .arg(from_c ? QString::fromStdString(from_c->name)
                                            : QString::fromStdString(e->from),
                                     to_c ? QString::fromStdString(to_c->name)
                                          : QString::fromStdString(e->to),
                                     shown.isEmpty() ? QString() : QStringLiteral(": ") + shown,
                                     QString::fromStdString(e->style.empty() ? "?" : e->style));
        auto* lbl = new QLabel(txt, edges_group_);
        lbl->setWordWrap(true);
        lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        edges_layout_->addWidget(lbl);
        if (++edge_count >= 6) break;
      }
      if (edge_count >= 6) break;
    }
    edges_group_->setVisible(edge_count > 0);

    if (show_mechanics_) {
      QStringList mech;
      mech << QStringLiteral("Region ID: %1").arg(QString::fromStdString(r->id));
      if (r->has_uv) {
        mech << QStringLiteral("World UV: (%1, %2)")
                    .arg(r->world_u, 0, 'f', 3)
                    .arg(r->world_v, 0, 'f', 3);
      }
      if (!index_.plate.sha256.empty()) {
        mech << QStringLiteral("Plate: %1 (%2x%3 · sha256 %4…)")
                    .arg(QString::fromStdString(index_.plate.path), QString::number(index_.plate.width),
                         QString::number(index_.plate.height),
                         QString::fromStdString(index_.plate.sha256.substr(0, 12)));
      }
      mechanics_body_->setText(mech.join("\n"));
      mechanics_group_->show();
    } else {
      mechanics_group_->hide();
    }

    source_text_label_->setText(QString::fromStdString(format_source_summary(r->source)));
    refresh_last_changed_row();
    source_group_->show();
    refresh_mentions_section();
    if (animate_crossfade) trigger_inspector_crossfade();
    return;
  }

  if (selection_kind_ == SelectionKind::Building) {
    const auto fb =
        find_building(index_, selected_id_.toStdString(), selected_building_region_id_.toStdString());
    if (!fb.region || !fb.building) return;
    const auto& r = *fb.region;
    const auto& b = *fb.building;

    bind_region_medallion(hero_avatar_, r);
    hero_avatar_->show();

    title_label_->setText(QString::fromStdString(b.title));
    const QString bkind = b.kind.empty() ? QStringLiteral("?") : QString::fromStdString(b.kind);
    kind_chip_->setText(QStringLiteral("Building · %1").arg(bkind));
    kind_chip_->setStyleSheet(chip_style("#193136", "#9ce6f5", "#3f8291"));
    kind_chip_->show();

    primary_conf_chip_->setText(
        QStringLiteral("Site: %1")
            .arg(QString::fromStdString(display_confidence(b.placement_confidence))));
    primary_conf_chip_->setStyleSheet(confidence_chip_style(b.placement_confidence));
    primary_conf_chip_->show();

    secondary_conf_chip_->setText(
        QStringLiteral("Spot: %1")
            .arg(QString::fromStdString(display_coord_confidence(b.coord_confidence))));
    secondary_conf_chip_->setStyleSheet(confidence_chip_style(b.coord_confidence));
    secondary_conf_chip_->show();

    description_label_->setText(
        QStringLiteral("Site inside %1.").arg(QString::fromStdString(r.title)));

    buildings_group_->show();
    open_review_btn_->hide();
    if (export_char_sheet_btn_) export_char_sheet_btn_->hide();

    links_group_->setTitle(QStringLiteral("Parent Region"));
    auto* rbtn = new QPushButton(QString::fromStdString(r.title), links_group_);
    rbtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    rbtn->setCursor(Qt::PointingHandCursor);
    rbtn->setStyleSheet(
        "QPushButton { text-align: left; padding: 6px 10px; background: #241913; "
        "color: #f0e2d0; border: 1px solid #4d3627; border-radius: 6px; }"
        "QPushButton:hover { background: #36241b; border-color: #e5b254; }");
    const QString rid_q = QString::fromStdString(r.id);
    connect(rbtn, &QPushButton::clicked, this, [this, rid_q]() { select_pin(rid_q, true); });
    links_layout_->addWidget(rbtn);
    links_group_->show();
    edges_group_->hide();

    if (show_mechanics_) {
      QStringList mech;
      mech << QStringLiteral("Building ID: %1 · Region: %2")
                  .arg(QString::fromStdString(b.id), QString::fromStdString(r.id));
      if (b.has_uv) {
        mech << QStringLiteral("World UV: (%1, %2)")
                    .arg(b.world_u, 0, 'f', 3)
                    .arg(b.world_v, 0, 'f', 3);
      }
      mechanics_body_->setText(mech.join("\n"));
      mechanics_group_->show();
    } else {
      mechanics_group_->hide();
    }

    source_text_label_->setText(QString::fromStdString(format_source_summary(b.source)));
    refresh_last_changed_row();
    source_group_->show();
    refresh_mentions_section();
    if (animate_crossfade) trigger_inspector_crossfade();
    return;
  }

  if (selection_kind_ == SelectionKind::Character) {
    const auto* ch = find_character(index_, selected_id_.toStdString());
    if (!ch) return;
    bind_character_avatar(hero_avatar_, *ch, QStringLiteral("full"));
    hero_avatar_->show();

    title_label_->setText(QString::fromStdString(ch->name));
    kind_chip_->setText(QString::fromStdString(ch->kind.empty() ? "?" : ch->kind));
    kind_chip_->setStyleSheet(chip_style("#2c1e2f", "#f0b8ff", "#8d58a3"));
    kind_chip_->show();

    primary_conf_chip_->setText(
        QStringLiteral("Confidence: %1")
            .arg(QString::fromStdString(display_confidence(ch->confidence))));
    primary_conf_chip_->setStyleSheet(confidence_chip_style(ch->confidence));
    primary_conf_chip_->show();

    if (ch->squad > 0) {
      secondary_conf_chip_->setText(QStringLiteral("Squad %1").arg(ch->squad));
      secondary_conf_chip_->setStyleSheet(chip_style("#1d2c3b", "#a9d4ff", "#4c7fb0"));
      secondary_conf_chip_->show();
    } else {
      secondary_conf_chip_->hide();
    }

    // Clean display prose (raw ** stripped; never modifies source markdown!).
    QStringList desc_lines;
    if (!ch->lore.quote.empty()) {
      desc_lines << QString::fromStdString(clean_lore_prose_for_display(ch->lore.quote));
    }
    // The brief quote is the brief's heading ("Character 1 Design Brief — …"); it is cited
    // under Source Citation, not repeated as prose.
    if (!ch->aliases.empty()) {
      QStringList al;
      for (const auto& a : ch->aliases) al << QString::fromStdString(a);
      desc_lines << QStringLiteral("Aliases: %1").arg(al.join(", "));
    }
    description_label_->setText(desc_lines.isEmpty() ? QStringLiteral("?")
                                                     : desc_lines.join("\n"));

    buildings_group_->hide();
    open_review_btn_->setVisible(ch->portrait.available && !ch->portrait.path.empty() &&
                                 navigate_cb_ != nullptr);
    if (export_char_sheet_btn_) export_char_sheet_btn_->show();
    show_in_cast_btn_->setVisible(navigate_cb_ != nullptr);

    // Linked Regions.
    const auto regs = regions_for_character(index_, ch->id);
    links_group_->setTitle(QStringLiteral("Linked Regions (%1)").arg(regs.size()));
    if (regs.empty()) {
      links_layout_->addWidget(
          new QLabel(QStringLiteral("Origin / Regions: ? (open lore question)"), links_group_));
    } else {
      for (const auto& rl : regs) {
        const auto* r = find_region(index_, rl.region_id);
        const QString rtitle =
            r ? QString::fromStdString(r->title) : QString::fromStdString(rl.region_id);
        const QString role = QString::fromStdString(display_role(rl.role));
        const QString conf = QString::fromStdString(display_confidence(rl.confidence));
        auto* btn = new QPushButton(
            QStringLiteral("%1   [%2]   (%3)").arg(rtitle, role, conf), links_group_);
        btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString::fromStdString(format_source_summary(rl.source)));
        btn->setStyleSheet(
            "QPushButton { text-align: left; padding: 6px 10px; background: #241913; "
            "color: #f0e2d0; border: 1px solid #4d3627; border-radius: 6px; }"
            "QPushButton:hover { background: #36241b; border-color: #e5b254; }");
        const QString rid = QString::fromStdString(rl.region_id);
        connect(btn, &QPushButton::clicked, this, [this, rid]() { select_pin(rid, true); });
        links_layout_->addWidget(btn);
      }
    }
    links_group_->show();

    // §7 Relationships with peer 36 px circular portraits & clean 2-line rows.
    // Several §7 edges between the same pair in the same direction and style (e.g. Sabine ->
    // Charlotte: a story label and a mechanics-only label) fold into one row; labels join,
    // and a label that is empty with GDD off adds nothing.
    struct EdgeRow {
      const AtlasGraphEdge* first = nullptr;
      QStringList texts;
    };
    std::vector<EdgeRow> edge_rows;
    for (const auto* e : edges_for_entity(index_, ch->id)) {
      const QString text = edge_text(e->label);
      auto same = std::find_if(edge_rows.begin(), edge_rows.end(), [&](const EdgeRow& r) {
        return r.first->from == e->from && r.first->to == e->to && r.first->style == e->style;
      });
      if (same == edge_rows.end()) {
        edge_rows.push_back({e, {}});
        same = std::prev(edge_rows.end());
      }
      if (!text.isEmpty() && !same->texts.contains(text)) same->texts << text;
    }
    int shown_edges = 0;
    for (const auto& row : edge_rows) {
      const auto* e = row.first;
      const bool outgoing = (e->from == ch->id);
      const std::string peer_id = outgoing ? e->to : e->from;
      const auto* peer = find_character(index_, peer_id);
      const QString peer_name =
          peer ? QString::fromStdString(peer->name) : QString::fromStdString(peer_id);
      const QString arrow = outgoing ? QStringLiteral("→") : QStringLiteral("←");
      const QString style_tag =
          (e->style == "dashed") ? QStringLiteral("inferred") : QString::fromStdString(e->style);
      const QString rel_text = row.texts.join(QStringLiteral("; "));

      auto* row_frame = new ClickableCardFrame(edges_group_);
      row_frame->setStyleSheet(
          "ClickableCardFrame { background: #1e1612; border: 1px solid #463022; border-radius: 7px; }"
          "ClickableCardFrame:hover { background: #2c2019; border-color: #e5b254; }");
      auto* row_lay = new QHBoxLayout(row_frame);
      row_lay->setContentsMargins(8, 6, 8, 6);
      row_lay->setSpacing(8);

      auto* av = new AtlasAvatarWidget(32, row_frame);
      if (peer) {
        bind_character_avatar(av, *peer, QStringLiteral("thumb"));
      } else {
        av->set_character_visual(QStringLiteral("?"), PortraitVisualState::Missing,
                                 QStringLiteral("?"), QColor("#9e9084"), true);
      }
      row_lay->addWidget(av, 0, Qt::AlignVCenter);

      auto* text_col = new QVBoxLayout();
      text_col->setContentsMargins(0, 0, 0, 0);
      text_col->setSpacing(2);
      auto* head_lbl = new QLabel(QStringLiteral("%1 %2  [%3]").arg(arrow, peer_name, style_tag),
                                  row_frame);
      head_lbl->setWordWrap(true);
      head_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      head_lbl->setStyleSheet(
          "QLabel { background: transparent; border: none; color: #f2e6d6; font-weight: bold; }");
      text_col->addWidget(head_lbl);
      if (!rel_text.isEmpty()) {
        auto* rel_lbl = new QLabel(rel_text, row_frame);
        rel_lbl->setWordWrap(true);
        rel_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        rel_lbl->setStyleSheet(
            "QLabel { background: transparent; border: none; color: #c7b4a1; font-size: 11px; }");
        text_col->addWidget(rel_lbl);
      }
      row_lay->addLayout(text_col, 1);

      const QString pid = QString::fromStdString(peer_id);
      connect(row_frame, &ClickableCardFrame::clicked, this, [this, pid]() {
        if (!select_character(pid, true)) {
          if (!select_faction(pid)) select_pin(pid, true);
        }
      });
      edges_layout_->addWidget(row_frame);
      ++shown_edges;
    }
    edges_group_->setTitle(QStringLiteral("§7 Relationships (%1)").arg(shown_edges));
    edges_group_->setVisible(shown_edges > 0);

    if (show_mechanics_) {
      QStringList mech;
      mech << QStringLiteral("Character ID: %1 · Kind: %2")
                  .arg(QString::fromStdString(ch->id), QString::fromStdString(ch->kind));
      if (ch->squad > 0) mech << QStringLiteral("Squad: %1").arg(ch->squad);
      const auto facs = factions_for_character(index_, ch->id);
      if (!facs.empty()) {
        QStringList fn;
        for (const auto* f : facs) fn << QString::fromStdString(f->name);
        mech << QStringLiteral("Factions: %1").arg(fn.join(", "));
      }
      if (!ch->brief.file.empty()) {
        mech << QStringLiteral("Design brief: %1").arg(QString::fromStdString(ch->brief.file));
      }
      if (ch->portrait.available) {
        mech << QStringLiteral("Portrait: %1 (tier: %2)")
                    .arg(QString::fromStdString(ch->portrait.path),
                         QString::fromStdString(ch->portrait.tier.empty() ? "null"
                                                                          : ch->portrait.tier));
      }
      mechanics_body_->setText(mech.join("\n"));
      mechanics_group_->show();
    } else {
      mechanics_group_->hide();
    }

    QStringList sources;
    if (!ch->lore.empty()) {
      sources << QStringLiteral("Lore: %1")
                     .arg(QString::fromStdString(format_source_summary(ch->lore)));
    }
    if (!ch->brief.empty()) {
      sources << QStringLiteral("Brief: %1")
                     .arg(QString::fromStdString(format_source_summary(ch->brief)));
    }
    if (sources.isEmpty()) sources << QStringLiteral("?");
    source_text_label_->setText(sources.join("\n"));
    refresh_last_changed_row();
    source_group_->show();
    refresh_mentions_section();
    if (animate_crossfade) trigger_inspector_crossfade();
    return;
  }

  if (selection_kind_ == SelectionKind::Faction) {
    const auto* fac = find_faction(index_, selected_id_.toStdString());
    if (!fac) return;
    hero_avatar_->set_character_visual(QString::fromStdString(character_initials(fac->name)),
                                       PortraitVisualState::NormalHigherTier, QString(),
                                       QColor("#b086e0"), is_dashed_confidence(fac->confidence));
    hero_avatar_->show();
    title_label_->setText(QString::fromStdString(fac->name));
    kind_chip_->setText(QStringLiteral("Faction"));
    kind_chip_->setStyleSheet(chip_style("#26291a", "#d9e89b", "#7c8c3d"));
    kind_chip_->show();
    primary_conf_chip_->setText(
        QStringLiteral("Confidence: %1")
            .arg(QString::fromStdString(display_confidence(fac->confidence))));
    primary_conf_chip_->setStyleSheet(confidence_chip_style(fac->confidence));
    primary_conf_chip_->show();
    secondary_conf_chip_->hide();
    description_label_->setText(
        fac->source.quote.empty()
            ? QStringLiteral("?")
            : QString::fromStdString(clean_lore_prose_for_display(fac->source.quote)));

    buildings_group_->hide();
    open_review_btn_->hide();
    if (export_char_sheet_btn_) export_char_sheet_btn_->hide();

    links_group_->setTitle(QStringLiteral("Members (%1)").arg(fac->members.size()));
    for (const auto& mid : fac->members) {
      const auto* ch = find_character(index_, mid);
      auto* btn = new QPushButton(
          ch ? QString::fromStdString(ch->name) : QString::fromStdString(mid), links_group_);
      btn->setCursor(Qt::PointingHandCursor);
      const QString cid = QString::fromStdString(mid);
      connect(btn, &QPushButton::clicked, this, [this, cid]() { select_character(cid, true); });
      links_layout_->addWidget(btn);
    }
    links_group_->show();
    edges_group_->hide();
    mechanics_group_->hide();
    source_text_label_->setText(QString::fromStdString(format_source_summary(fac->source)));
    refresh_last_changed_row();
    source_group_->show();
    refresh_mentions_section();
    if (animate_crossfade) trigger_inspector_crossfade();
  }
}

}  // namespace rp::dashboard::atlas_shell
