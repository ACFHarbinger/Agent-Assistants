#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::refresh_inspector_character(bool animate_crossfade) {
  const auto* ch = find_character(index_, selected_id_.toStdString());
  if (!ch) return;
  bind_character_avatar(hero_avatar_, *ch, QStringLiteral("full"));
  hero_avatar_->show();

  title_label_->setText(QString::fromStdString(ch->name));
  kind_chip_->setText(QString::fromStdString(ch->kind.empty() ? "?" : ch->kind));
  atlas::set_style(kind_chip_, chip_style("#2c1e2f", "#f0b8ff", "#8d58a3"));
  kind_chip_->show();

  primary_conf_chip_->setText(
      QStringLiteral("Confidence: %1")
          .arg(QString::fromStdString(display_confidence(ch->confidence))));
  atlas::set_style(primary_conf_chip_, confidence_chip_style(ch->confidence));
  primary_conf_chip_->show();

  if (ch->squad > 0) {
    secondary_conf_chip_->setText(QStringLiteral("Squad %1").arg(ch->squad));
    atlas::set_style(secondary_conf_chip_, chip_style("#1d2c3b", "#a9d4ff", "#4c7fb0"));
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
      atlas::set_style(btn,
          "QPushButton { text-align: left; padding: @space_sm @space_lg; background: @button_bg; "
          "color: @text; border: 1px solid @button_border; border-radius: @radius_sm; }"
          "QPushButton:hover { background: @button_hover; border-color: @accent; }");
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
    atlas::set_style(row_frame,
        "ClickableCardFrame { background: @surface; border: 1px solid @border; border-radius: @radius_sm; }"
        "ClickableCardFrame:hover { background: @surface_hover; border-color: @accent; }");
    auto* row_lay = new QHBoxLayout(row_frame);
    ui::theme_gaps(row_frame, row_lay, "space_md", {"space_md", "space_sm"});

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
    atlas::set_style(head_lbl,
        "QLabel { background: transparent; border: none; color: @text; font-weight: bold; }");
    text_col->addWidget(head_lbl);
    if (!rel_text.isEmpty()) {
      auto* rel_lbl = new QLabel(rel_text, row_frame);
      rel_lbl->setWordWrap(true);
      rel_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      atlas::set_style(rel_lbl,
          "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; }");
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

}  // namespace rp::dashboard::atlas_shell
