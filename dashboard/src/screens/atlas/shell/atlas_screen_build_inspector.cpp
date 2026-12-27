#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::build_inspector_tab() {
  // ---- Drawer Tab 0: Inspector ----
  inspector_scroll_ = new QScrollArea(drawer_stack_);
  inspector_scroll_->setWidgetResizable(true);
  inspector_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  inspector_body_ = new QWidget(inspector_scroll_);
  inspector_body_->setMinimumWidth(0);
  auto* right_lay = new QVBoxLayout(inspector_body_);
  ui::theme_gaps(inspector_body_, right_lay, "space_lg", {"space_sm", "space_xs", "space_md", "space_lg"});

  // Causeway Island (3) quick-switch card (shown on Causeway cluster click).
  causeway_group_ = new QGroupBox(QStringLiteral("Causeway Island (3) — Select a Site"),
                                  inspector_body_);
  auto* cw_outer = new QVBoxLayout(causeway_group_);
  ui::theme_gaps(causeway_group_, cw_outer, "space_sm");
  auto* cw_hdr = new QHBoxLayout();
  auto* cw_note = new QLabel(QStringLiteral("Click a site to inspect its canon & focus on map:"),
                             causeway_group_);
  cw_note->setWordWrap(true);
  auto* cw_close = new QPushButton(QStringLiteral("Hide"), causeway_group_);
  cw_close->setMinimumWidth(54);
  connect(cw_close, &QPushButton::clicked, this, [this]() { close_causeway_cluster_list(); });
  cw_hdr->addWidget(cw_note, 1);
  cw_hdr->addWidget(cw_close);
  cw_outer->addLayout(cw_hdr);
  causeway_list_layout_ = new QVBoxLayout();
  ui::theme_gaps(causeway_group_, causeway_list_layout_, "5");
  cw_outer->addLayout(causeway_list_layout_);
  causeway_group_->hide();
  right_lay->addWidget(causeway_group_);

  // §7 Graph "How are they connected?" shortest-path finder card (#313).
  // Shown in 2D Graph view (or whenever a path query is active).
  connection_panel_ = new AtlasConnectionPanel(inspector_body_);
  connection_panel_->hide();
  connect(connection_panel_, &AtlasConnectionPanel::path_changed, this,
          [this](const rp::dashboard::atlas_graph::PathFindResult& res) {
            if (graph_widget_) {
              if (res.active()) {
                graph_widget_->set_highlighted_paths(res);
              } else {
                graph_widget_->clear_highlighted_paths();
              }
            }
            sync_connection_panel_visibility();
            if (res.active() && status_cb_) status_cb_(res.summary);
          });
  connect(connection_panel_, &AtlasConnectionPanel::entity_selected, this,
          [this](const QString& id) {
            if (!id.isEmpty()) on_graph_entity_clicked(id);
          });
  connect(connection_panel_, &AtlasConnectionPanel::source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  right_lay->addWidget(connection_panel_);

  // Hero Inspector Card (Portrait / Medallion + Title + Split Confidence + Deep Link + Prose).
  inspector_card_ = new QFrame(inspector_body_);
  inspector_card_->setFrameShape(QFrame::StyledPanel);
  atlas::set_style(inspector_card_,
      "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_md; }");
  auto* card_lay = new QVBoxLayout(inspector_card_);
  ui::theme_gaps(inspector_card_, card_lay, "space_md", {"space_xl"});

  auto* hero_row = new QHBoxLayout();
  ui::theme_gaps(inspector_card_, hero_row, "space_xl");
  hero_avatar_ = new AtlasAvatarWidget(96, inspector_card_);
  hero_avatar_->hide();
  hero_row->addWidget(hero_avatar_, 0, Qt::AlignTop);

  auto* meta_col = new QVBoxLayout();
  ui::theme_gaps(inspector_card_, meta_col, "5");

  title_label_ = new QLabel(QStringLiteral("Select a pin or character"), inspector_card_);
  QFont tf = title_label_->font();
  tf.setPointSize(tf.pointSize() + 3);
  tf.setBold(true);
  title_label_->setFont(tf);
  title_label_->setWordWrap(true);
  title_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(title_label_, "QLabel { background: transparent; border: none; color: @text; }");
  meta_col->addWidget(title_label_);

  auto* conf_col = new QVBoxLayout();
  ui::theme_gaps(inspector_card_, conf_col, "space_xs");
  auto* conf_row1 = new QHBoxLayout();
  ui::theme_gaps(inspector_card_, conf_row1, "space_sm");
  primary_conf_chip_ = new QLabel("", inspector_card_);
  primary_conf_chip_->hide();
  conf_row1->addWidget(primary_conf_chip_);
  conf_row1->addStretch(1);
  conf_col->addLayout(conf_row1);

  auto* conf_row2 = new QHBoxLayout();
  ui::theme_gaps(inspector_card_, conf_row2, "space_sm");
  secondary_conf_chip_ = new QLabel("", inspector_card_);
  secondary_conf_chip_->hide();
  kind_chip_ = new QLabel("", inspector_card_);
  kind_chip_->hide();
  conf_row2->addWidget(secondary_conf_chip_);
  conf_row2->addWidget(kind_chip_);
  conf_row2->addStretch(1);
  conf_col->addLayout(conf_row2);
  meta_col->addLayout(conf_col);

  deeplink_btn_ = new QPushButton("", inspector_card_);
  deeplink_btn_->setFlat(true);
  deeplink_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  deeplink_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(deeplink_btn_,
      "QPushButton { text-align: left; color: @info; background: transparent; border: none; "
      "padding: 0; font-family: monospace; font-size: @fs_caption; }"
      "QPushButton:hover { text-decoration: underline; }");
  deeplink_btn_->setToolTip(QStringLiteral("Click to copy deep link URI to clipboard"));
  deeplink_btn_->hide();
  connect(deeplink_btn_, &QPushButton::clicked, this, [this]() {
    const QString uri = active_deep_link();
    if (!uri.isEmpty()) {
      if (auto* cb = QApplication::clipboard()) cb->setText(uri);
      if (status_cb_) status_cb_("Copied deep link: " + uri.toStdString());
    }
  });
  meta_col->addWidget(deeplink_btn_);

  inspector_open_questions_btn_ = new QPushButton(QStringLiteral("Open questions: 0"), inspector_card_);
  inspector_open_questions_btn_->setFlat(true);
  inspector_open_questions_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  inspector_open_questions_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(inspector_open_questions_btn_,
      "QPushButton { text-align: left; color: @accent; background: transparent; border: none; "
      "padding: @space_xxs 0 0 0; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { color: @text; text-decoration: underline; }"
      "QPushButton:disabled { color: @disabled_text; font-weight: normal; }");
  inspector_open_questions_btn_->setToolTip(
      QStringLiteral("Jump to this entity's open questions in the Gaps tab (#302)"));
  inspector_open_questions_btn_->hide();
  connect(inspector_open_questions_btn_, &QPushButton::clicked, this, [this]() {
    open_entity_open_questions(active_open_questions_group_id_);
  });
  meta_col->addWidget(inspector_open_questions_btn_);
  meta_col->addStretch(1);
  hero_row->addLayout(meta_col, 1);
  card_lay->addLayout(hero_row);

  description_label_ = new QLabel(
      QStringLiteral("Click any pin on the map, open Directory / Open Gaps, or press Ctrl+K to jump to a pin or character."),
      inspector_card_);
  description_label_->setWordWrap(true);
  description_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(description_label_,
      "QLabel { background: transparent; border: none; color: @text_secondary; padding-top: @space_xs; }");
  card_lay->addWidget(description_label_);
  right_lay->addWidget(inspector_card_);

  // Inspector "What's missing" completeness checklist card (#318).
  completeness_card_ = new AtlasCompletenessCard(inspector_body_);
  connect(completeness_card_, &AtlasCompletenessCard::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  completeness_card_->hide();
  right_lay->addWidget(completeness_card_);

  // 3D Buildings & Sites card (Region view hook for lane U6 #278).
  buildings_group_ = new QGroupBox(QStringLiteral("3D Buildings && Sites (U6 · Qt Quick 3D)"),
                                   inspector_body_);
  auto* bld_lay = new QVBoxLayout(buildings_group_);
  ui::theme_gaps(buildings_group_, bld_lay, "space_sm");
  buildings_note_ = new QLabel(
      QStringLiteral("Local glTF models open on demand; Atlas never starts Blender or ComfyUI."),
      buildings_group_);
  buildings_note_->setWordWrap(true);
  buildings_note_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(buildings_note_, "QLabel { color: @text_secondary; font-size: @fs_caption; }");
  enter_street_view_btn_ = new QPushButton(QStringLiteral("Enter Street View"), buildings_group_);
  enter_street_view_btn_->setObjectName(QStringLiteral("atlasEnterStreetViewBtn"));
  enter_street_view_btn_->setCursor(Qt::PointingHandCursor);
  enter_street_view_btn_->setToolTip(QStringLiteral(
      "Explore this region's 3D street scene directly (same as zooming past 7.2x on the map)"));
  atlas::set_style(enter_street_view_btn_,
      "QPushButton { background: @button_bg; color: @ok; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_sm @space_xl; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }"
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; border-color: @button_border; }");
  connect(enter_street_view_btn_, &QPushButton::clicked, this,
          [this]() { enter_street_view_for_selection(); });
#ifndef RP_ATLAS_HAS_SCENE_VIEW
  enter_street_view_btn_->setEnabled(false);
  enter_street_view_btn_->setToolTip(QStringLiteral("Street View scene module not enabled in this build"));
#endif
  enter_street_view_btn_->hide();

  inspect_3d_btn_ = new QPushButton(QStringLiteral("Inspect 3D ↗"), buildings_group_);
  inspect_3d_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(inspect_3d_btn_,
      "QPushButton { background: @accent; color: @accent_text; border: none; border-radius: @radius_md; "
      "padding: @space_sm @space_xl; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(inspect_3d_btn_, &QPushButton::clicked, this, [this]() {
    if (selection_kind_ == SelectionKind::Region && !selected_id_.isEmpty()) {
      emit open_building_viewer_requested(selected_id_);
      open_building_viewer(selected_id_);
    } else if (selection_kind_ == SelectionKind::Building && !selected_building_region_id_.isEmpty()) {
      emit open_building_viewer_requested(selected_building_region_id_);
      open_building_viewer(selected_building_region_id_, selected_id_);
    }
  });
#ifndef RP_ATLAS_HAS_BUILDING_VIEWER
  inspect_3d_btn_->setEnabled(false);
  inspect_3d_btn_->setToolTip(QStringLiteral("Qt Quick 3D module not present in this build"));
#endif
  bld_lay->addWidget(buildings_note_);
  buildings_list_layout_ = new QVBoxLayout();
  ui::theme_gaps(buildings_group_, buildings_list_layout_, "space_xs");
  bld_lay->addLayout(buildings_list_layout_);
  auto* bld_btn_row = new QHBoxLayout();
  ui::theme_gaps(buildings_group_, bld_btn_row, "space_sm");
  bld_btn_row->addStretch(1);
  bld_btn_row->addWidget(enter_street_view_btn_);
  bld_btn_row->addWidget(inspect_3d_btn_);
  bld_lay->addLayout(bld_btn_row);
  buildings_group_->hide();
  right_lay->addWidget(buildings_group_);

  // Typed Character / Region Links section (with 36 px circular portraits!).
  links_group_ = new QGroupBox(QStringLiteral("Typed Links"), inspector_body_);
  links_layout_ = new QVBoxLayout(links_group_);
  ui::theme_gaps(links_group_, links_layout_, "space_sm");
  links_group_->hide();
  right_lay->addWidget(links_group_);

  // Connected §7 Relationships section.
  edges_group_ = new QGroupBox(QStringLiteral("§7 Relationships"), inspector_body_);
  edges_layout_ = new QVBoxLayout(edges_group_);
  ui::theme_gaps(edges_group_, edges_layout_, "space_sm");
  edges_group_->hide();
  right_lay->addWidget(edges_group_);

  // GDD / Mechanics box (hidden while show_mechanics_ == false, Roadmap Rule 4).
  mechanics_group_ = new QGroupBox(QStringLiteral("GDD / Mechanics (Toggle G)"), inspector_body_);
  auto* mech_lay = new QVBoxLayout(mechanics_group_);
  mechanics_body_ = new QLabel("", mechanics_group_);
  mechanics_body_->setWordWrap(true);
  mechanics_body_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  mech_lay->addWidget(mechanics_body_);
  mechanics_group_->hide();
  right_lay->addWidget(mechanics_group_);

  // Source Citation + Last Changed provenance (#296) + Open Source / Open in Review action row.
  source_group_ = new QGroupBox(QStringLiteral("Source Citation (Read-Only)"), inspector_body_);
  auto* src_lay = new QVBoxLayout(source_group_);
  ui::theme_gaps(source_group_, src_lay, "space_sm");
  source_text_label_ = new QLabel(QStringLiteral("?"), source_group_);
  source_text_label_->setWordWrap(true);
  source_text_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  src_lay->addWidget(source_text_label_);

  // Compact "Last changed" provenance block (#296, from GET /lore/changes).
  last_changed_frame_ = new QFrame(source_group_);
  atlas::set_style(last_changed_frame_,
      "QFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm; }");
  auto* lc_lay = new QVBoxLayout(last_changed_frame_);
  ui::theme_gaps(last_changed_frame_, lc_lay, "space_xxs", {"space_md", "space_sm"});
  auto* lc_hdr = new QHBoxLayout();
  ui::theme_gaps(last_changed_frame_, lc_hdr, "space_sm");
  auto* lc_title = new QLabel(QStringLiteral("Last changed"), last_changed_frame_);
  atlas::set_style(lc_title,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-weight: bold; "
      "font-size: @fs_caption; }");
  lc_hdr->addWidget(lc_title);

  last_changed_sha_btn_ = new QPushButton(QStringLiteral("?"), last_changed_frame_);
  last_changed_sha_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(last_changed_sha_btn_,
      "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_caption; "
      "font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }");
  connect(last_changed_sha_btn_, &QPushButton::clicked, this, [this]() {
    if (!last_changed_full_sha_.isEmpty()) copy_commit_sha(last_changed_full_sha_);
  });
  last_changed_sha_btn_->hide();
  lc_hdr->addWidget(last_changed_sha_btn_);

  last_changed_retry_btn_ = new QPushButton(QStringLiteral("Retry"), last_changed_frame_);
  last_changed_retry_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(last_changed_retry_btn_,
      "QPushButton { background: @button_bg; color: @accent; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(last_changed_retry_btn_, &QPushButton::clicked, this,
          [this]() { refresh_entity_changes(); });
  last_changed_retry_btn_->hide();
  lc_hdr->addWidget(last_changed_retry_btn_);
  lc_hdr->addStretch(1);
  lc_lay->addLayout(lc_hdr);

  last_changed_label_ = new QLabel(QStringLiteral("?"), last_changed_frame_);
  last_changed_label_->setWordWrap(true);
  last_changed_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(last_changed_label_,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; }");
  lc_lay->addWidget(last_changed_label_);
  src_lay->addWidget(last_changed_frame_);
  auto* src_btns = new QHBoxLayout();
  ui::theme_gaps(source_group_, src_btns, "space_md");
  open_source_btn_ = new QPushButton(QStringLiteral("Open Source (O)"), source_group_);
  open_source_btn_->setCursor(Qt::PointingHandCursor);
  open_source_btn_->setToolTip(
      QStringLiteral("Open the cited markdown file at its source line (read-only)"));
  connect(open_source_btn_, &QPushButton::clicked, this, [this]() { open_selected_source(true); });
  src_btns->addWidget(open_source_btn_, 1);

  open_review_btn_ = new QPushButton(QStringLiteral("Open in Review ↗"), source_group_);
  open_review_btn_->setCursor(Qt::PointingHandCursor);
  open_review_btn_->setToolTip(
      QStringLiteral("Jump to this portrait's folder in Review (Roadmap Rule 8)"));
  atlas::set_style(open_review_btn_,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xs @space_lg; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; }");
  connect(open_review_btn_, &QPushButton::clicked, this, [this]() {
    if (!navigate_cb_ || selection_kind_ != SelectionKind::Character) return;
    const auto* ch = find_character(index_, selected_id_.toStdString());
    if (!ch || ch->portrait.path.empty()) return;
    std::string rel = ch->portrait.path;
    const std::string prefix = "game/art/concepts/";
    if (rel.rfind(prefix, 0) == 0) rel = rel.substr(prefix.size());
    rp::dashboard::NavigationRequest req;
    req.screen_id = "review";
    req.params["library"] = "concepts";
    req.params["path"] = rel;
    navigate_cb_(req);
  });
  open_review_btn_->hide();
  src_btns->addWidget(open_review_btn_);
  src_lay->addLayout(src_btns);

  export_char_sheet_btn_ = new QPushButton(QStringLiteral("Export character sheet…"), source_group_);
  export_char_sheet_btn_->setCursor(Qt::PointingHandCursor);
  export_char_sheet_btn_->setToolTip(QStringLiteral(
      "Render a PNG character sheet card to ~/RoguePlay-Data/atlas/exports/ (honours Safe Share, #309)"));
  atlas::set_style(export_char_sheet_btn_,
      "QPushButton { background: @button_bg; color: @accent; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_xs @space_lg; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }");
  connect(export_char_sheet_btn_, &QPushButton::clicked, this,
          [this]() { open_character_sheet_export_dialog(); });
  export_char_sheet_btn_->hide();
  src_lay->addWidget(export_char_sheet_btn_);

  show_in_cast_btn_ = new QPushButton(QStringLiteral("Show in Cast ↗"), source_group_);
  show_in_cast_btn_->setCursor(Qt::PointingHandCursor);
  show_in_cast_btn_->setToolTip(QStringLiteral(
      "Open this character's profile on the Cast screen, if a card has the same id"));
  atlas::set_style(show_in_cast_btn_, open_review_btn_->property("atlasStylePattern").toString());
  connect(show_in_cast_btn_, &QPushButton::clicked, this, [this]() { show_selected_in_cast(); });
  show_in_cast_btn_->hide();
  src_lay->addWidget(show_in_cast_btn_);

  source_group_->hide();
  right_lay->addWidget(source_group_);

  // Collapsible "Mentions (N)" section (#301, from GET /lore/concordance #300).
  mentions_section_ = new AtlasMentionsSection(inspector_body_);
  connect(mentions_section_, &AtlasMentionsSection::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  connect(mentions_section_, &AtlasMentionsSection::retry_requested, this,
          [this]() { refresh_concordance(); });
  mentions_section_->hide();
  right_lay->addWidget(mentions_section_);

  right_lay->addStretch(1);
  inspector_scroll_->setWidget(inspector_body_);
  drawer_stack_->addWidget(inspector_scroll_);
}

}  // namespace rp::dashboard::atlas_shell
