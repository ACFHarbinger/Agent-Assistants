#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::apply_navigation(const rp::dashboard::NavigationRequest& request) {
  const AtlasRoute route = parse_atlas_route(request);
  if (!route.saved_view_name.empty()) {
    if (!index_loaded_) {
      pending_nav_ = request;
      return;
    }
    open_saved_view(QString::fromStdString(route.saved_view_name));
    return;
  }
  if (route.has_view_mode) {
    set_view_mode(route.view);
  }
  if (!index_loaded_) {
    if (!route.pin_id.empty() || !route.who_id.empty()) {
      pending_nav_ = request;
    }
    return;
  }
  if (!route.pin_id.empty()) {
    if (route.pin_id == "causeway" || route.pin_id == "causeway_island") {
      set_drawer_collapsed(false);
      set_drawer_tab(DrawerTab::Inspector);
      open_causeway_cluster_list();
    } else {
      select_pin(QString::fromStdString(route.pin_id), true);
    }
  } else if (!route.who_id.empty()) {
    select_character(QString::fromStdString(route.who_id), true);
  }
}

void AtlasWidget::apply_pending_navigation() {
  if (!pending_nav_.has_value()) return;
  const auto req = *pending_nav_;
  pending_nav_.reset();
  apply_navigation(req);
}

void AtlasWidget::sync_map_selection(bool focus_map) {
  if (!map_widget_) return;
  QString region;
  QString building;
  QSet<QString> highlights;
  if (selection_kind_ == SelectionKind::Region) {
    region = selected_id_;
  } else if (selection_kind_ == SelectionKind::Building) {
    region = selected_building_region_id_;
    building = selected_id_;
  } else if (selection_kind_ == SelectionKind::Character) {
    // The index can declare a link on either the character or the region.
    for (const auto& link : regions_for_character(index_, selected_id_.toStdString())) {
      if (const auto* site = find_region(index_, link.region_id)) {
        const auto id = QString::fromStdString(site->id);
        if (region.isEmpty()) region = id;
        highlights.insert(id);
      }
    }
  }
  map_widget_->set_selected_pin(region);
  if (focus_map && !region.isEmpty()) {
    map_widget_->focus_pin(region, selection_kind_ == SelectionKind::Character ? 2.0 : 2.4);
  }
  map_widget_->set_selected_building(building.isEmpty() ? QString() : region, building);
  if (!highlights.isEmpty()) map_widget_->set_highlighted_pins(highlights);
}

bool AtlasWidget::select_pin(const QString& pin_id, bool focus_map) {
  const auto* r = find_region(index_, pin_id.toStdString());
  if (!r) return false;
  const bool changed =
      (selection_kind_ != SelectionKind::Region || selected_id_ != QString::fromStdString(r->id));
  selection_kind_ = SelectionKind::Region;
  selected_id_ = QString::fromStdString(r->id);
  selected_building_region_id_.clear();
  if (!cluster_region_ids_.contains(selected_id_)) {
    close_causeway_cluster_list();
  }
  if (drawer_collapsed_) set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::Inspector);

  sync_map_selection(focus_map);
  sync_graph_selection();
  refresh_inspector(changed);
  emit selection_changed(QStringLiteral("pin"), selected_id_);
  return true;
}

bool AtlasWidget::select_building(const QString& region_id, const QString& building_id,
                                  bool focus_map) {
  const auto fb = find_building(index_, building_id.toStdString(), region_id.toStdString());
  if (!fb.region || !fb.building) return false;
  const QString bid = QString::fromStdString(fb.building->id);
  const QString rid = QString::fromStdString(fb.region->id);
  const bool changed = (selection_kind_ != SelectionKind::Building || selected_id_ != bid ||
                        selected_building_region_id_ != rid);
  selection_kind_ = SelectionKind::Building;
  selected_id_ = bid;
  selected_building_region_id_ = rid;
  close_causeway_cluster_list();
  if (drawer_collapsed_) set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::Inspector);

  sync_map_selection(focus_map);
  sync_graph_selection();
  refresh_inspector(changed);
  emit selection_changed(QStringLiteral("building"), selected_id_);
  return true;
}

bool AtlasWidget::select_character(const QString& who_id, bool focus_map) {
  const auto* ch = find_character(index_, who_id.toStdString());
  if (!ch) return false;
  const bool changed = (selection_kind_ != SelectionKind::Character ||
                        selected_id_ != QString::fromStdString(ch->id));
  selection_kind_ = SelectionKind::Character;
  selected_id_ = QString::fromStdString(ch->id);
  selected_building_region_id_.clear();
  close_causeway_cluster_list();
  if (drawer_collapsed_) set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::Inspector);

  sync_map_selection(focus_map);
  sync_graph_selection();
  refresh_inspector(changed);
  emit selection_changed(QStringLiteral("who"), selected_id_);
  return true;
}

bool AtlasWidget::select_faction(const QString& faction_id) {
  const auto* fac = find_faction(index_, faction_id.toStdString());
  if (!fac) return false;
  const bool changed = (selection_kind_ != SelectionKind::Faction ||
                        selected_id_ != QString::fromStdString(fac->id));
  selection_kind_ = SelectionKind::Faction;
  selected_id_ = QString::fromStdString(fac->id);
  selected_building_region_id_.clear();
  sync_map_selection(false);
  close_causeway_cluster_list();
  if (drawer_collapsed_) set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::Inspector);
  sync_graph_selection();
  refresh_inspector(changed);
  emit selection_changed(QStringLiteral("faction"), selected_id_);
  return true;
}

void AtlasWidget::open_causeway_cluster_list(const QStringList& member_ids) {
  populate_causeway_list(member_ids);
  if (causeway_group_) causeway_group_->show();
  if (inspector_scroll_) inspector_scroll_->verticalScrollBar()->setValue(0);
}

void AtlasWidget::close_causeway_cluster_list() {
  if (causeway_group_) causeway_group_->hide();
}

void AtlasWidget::populate_causeway_list(const QStringList& member_ids) {
  clear_layout(causeway_list_layout_);
  causeway_titles_.clear();
  cluster_region_ids_.clear();

  std::vector<const AtlasRegion*> members;
  if (member_ids.isEmpty()) {
    members = causeway_cluster_members(index_);
  } else {
    for (const auto& id : member_ids) {
      const auto* r = find_region(index_, id.toStdString());
      if (r && std::find(members.begin(), members.end(), r) == members.end()) members.push_back(r);
    }
  }
  const bool causeway = member_ids.isEmpty() ||
      (!members.empty() && std::all_of(members.begin(), members.end(), [](const auto* region) {
         return is_causeway_member_id(region->id);
       }));
  const auto title = causeway ? QStringLiteral("Causeway Island (%1) — Select a Site")
                              : QStringLiteral("Nearby regions (%1)");
  causeway_group_->setTitle(title.arg(members.size()));

  for (const auto* r : members) {
    causeway_titles_.push_back(QString::fromStdString(r->title));
    const QString label = QStringLiteral("%1\nPlacement: %2 · Coords: %3")
                              .arg(QString::fromStdString(r->title),
                                   QString::fromStdString(display_confidence(r->placement_confidence)),
                                   QString::fromStdString(display_coord_confidence(r->coord_confidence)));
    auto* btn = new QPushButton(label, causeway_group_);
    btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(QString::fromStdString(r->description));
    atlas::set_style(btn,
        "QPushButton { text-align: left; padding: @space_sm @space_lg; background: @button_bg; "
        "color: @text; border: 1px solid @button_border; border-radius: @radius_sm; }"
        "QPushButton:hover { background: @button_hover; border-color: @accent; }");
    const QString rid = QString::fromStdString(r->id);
    cluster_region_ids_.push_back(rid);
    connect(btn, &QPushButton::clicked, this, [this, rid]() { select_pin(rid, true); });
    causeway_list_layout_->addWidget(btn);
  }
  if (members.empty()) {
    causeway_list_layout_->addWidget(
        new QLabel(QStringLiteral("No sites from this group in the current index."),
                   causeway_group_));
  }
}

void AtlasWidget::set_view_mode(AtlasViewMode mode) {
  view_mode_ = mode;
  if (mode != AtlasViewMode::Map && nudge_mode()) set_nudge_mode(false);
  if (view_stack_) view_stack_->setCurrentIndex(view_mode_ == AtlasViewMode::Graph ? 1 : 0);
  sync_toolbar_state();
  sync_connection_panel_visibility();
  if (!restoring_filters_) {
    rp::dashboard::common::LayoutStore::save_filter_string(
        kScreenId, "view", mode == AtlasViewMode::Graph ? QStringLiteral("graph") : QStringLiteral("map"));
  }
}

void AtlasWidget::set_undecided_only(bool enabled) {
  undecided_only_ = enabled;
  sync_toolbar_state();
  if (!restoring_filters_) {
    rp::dashboard::common::LayoutStore::save_filter_bool(kScreenId, "undecided_only", enabled);
  }
  if (map_widget_) map_widget_->set_undecided_only(enabled);
  sync_graph_filters();
  refresh_directory();
}

QString AtlasWidget::edge_text(const std::string& label) const {
  return QString::fromStdString(show_mechanics_ ? label : lore_label(label));
}

void AtlasWidget::set_show_mechanics(bool enabled) {
  show_mechanics_ = enabled;
  sync_toolbar_state();
  if (!restoring_filters_) {
    rp::dashboard::common::LayoutStore::save_filter_bool(kScreenId, "show_mechanics", enabled);
  }
  sync_graph_filters();
  if (connection_panel_) connection_panel_->set_show_mechanics(enabled);
  refresh_inspector(false);
}

void AtlasWidget::set_safe_share(bool enabled) {
  if (safe_share_ == enabled) {
    sync_toolbar_state();
    return;
  }
  safe_share_ = enabled;
  ++portrait_generation_;
  sync_toolbar_state();
  if (map_widget_) map_widget_->set_safe_share(safe_share_);
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) w->set_safe_share(safe_share_);
#endif
  if (!restoring_filters_) {
    rp::dashboard::common::LayoutStore::save_filter_bool(kScreenId, "safe_share", enabled);
  }
  refresh_inspector(false);
  emit safe_share_changed(enabled);
}

void AtlasWidget::set_animations_enabled(bool enabled) {
  animations_enabled_ = enabled;
  sync_toolbar_state();
  if (map_widget_) map_widget_->set_animations_enabled(enabled);
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* graph = graph_3d_window()) graph->set_reduced_motion(!enabled);
#endif
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  if (auto* viewer = building_viewer_window()) viewer->set_reduced_motion(!enabled);
#endif
  if (!enabled) {
    if (drawer_anim_ && drawer_anim_->state() == QAbstractAnimation::Running) {
      drawer_anim_->stop();
      apply_drawer_width(drawer_collapsed_ ? 0 : expanded_drawer_width_, false);
    }
    if (crossfade_anim_ && crossfade_anim_->state() == QAbstractAnimation::Running) {
      crossfade_anim_->stop();
      if (inspector_opacity_) inspector_opacity_->setOpacity(1.0);
    }
  }
  if (!restoring_filters_) {
    rp::dashboard::common::LayoutStore::save_filter_bool(kScreenId, "animations", enabled);
  }
  emit animations_enabled_changed(enabled);
}

void AtlasWidget::set_drawer_collapsed(bool collapsed) {
  if (drawer_collapsed_ == collapsed) {
    sync_toolbar_state();
    return;
  }
  drawer_collapsed_ = collapsed;
  if (!collapsed && drawer_container_) {
    drawer_container_->show();
  }
  if (collapsed && main_splitter_) {
    const auto sz = main_splitter_->sizes();
    if (sz.size() == 2 && sz[1] >= 260) expanded_drawer_width_ = sz[1];
  }
  sync_toolbar_state();
  apply_drawer_width(collapsed ? 0 : expanded_drawer_width_, true);
}

void AtlasWidget::apply_drawer_width(int target_width, bool animate) {
  if (!main_splitter_) return;
  const int dur = animate ? effective_anim_duration_ms(kAnimDrawerSlideMs, animations_enabled_) : 0;
  last_drawer_anim_duration_ms_ = dur;

  const auto sz = main_splitter_->sizes();
  const int current_w = (sz.size() == 2) ? sz[1] : (drawer_collapsed_ ? 0 : expanded_drawer_width_);
  if (drawer_anim_) drawer_anim_->stop();

  if (dur <= 0 || !isVisible()) {
    const int total = std::max(target_width + 240, main_splitter_->width());
    main_splitter_->setSizes({std::max(0, total - target_width), target_width});
    if (drawer_collapsed_ && drawer_container_) drawer_container_->hide();
    return;
  }

  drawer_anim_->setDuration(dur);
  drawer_anim_->setStartValue(current_w);
  drawer_anim_->setEndValue(target_width);
  drawer_anim_->start();
}

void AtlasWidget::set_drawer_tab(DrawerTab tab) {
  drawer_tab_ = tab;
  sync_drawer_tabs();
  if (tab == DrawerTab::Changes && changes_panel_) {
    changes_panel_->ensure_loaded();
  } else if (tab == DrawerTab::Decisions && decisions_panel_) {
    decisions_panel_->ensure_loaded();
  } else if (tab == DrawerTab::Timeline && timeline_panel_) {
    timeline_panel_->ensure_loaded();
  }
}

void AtlasWidget::set_search_query(const QString& query) {
  if (search_edit_) search_edit_->setText(query);
}

QString AtlasWidget::search_query() const {
  return search_edit_ ? search_edit_->text() : QString();
}

void AtlasWidget::focus_search() {
  if (!search_edit_) return;
  search_edit_->setFocus(Qt::ShortcutFocusReason);
  search_edit_->selectAll();
}

void AtlasWidget::focus_active_canvas() {
  if (is_in_placeholder_scene()) {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
    if (scene_viewport_) scene_viewport_->setFocus(Qt::OtherFocusReason);
#endif
    return;
  }
  if (view_mode_ == AtlasViewMode::Graph) {
    if (graph_widget_) graph_widget_->setFocus(Qt::OtherFocusReason);
    return;
  }
  if (map_widget_) map_widget_->setFocus(Qt::OtherFocusReason);
}

void AtlasWidget::zoom_in() {
  if (view_mode_ == AtlasViewMode::Graph) {
    if (graph_widget_) {
      graph_widget_->zoom_in();
      return;
    }
  }
  if (map_widget_) map_widget_->zoom_in();
}

void AtlasWidget::zoom_out() {
  if (view_mode_ == AtlasViewMode::Graph) {
    if (graph_widget_) {
      graph_widget_->zoom_out();
      return;
    }
  }
  if (map_widget_) map_widget_->zoom_out();
}

void AtlasWidget::fit_map() {
  if (view_mode_ == AtlasViewMode::Graph) {
    if (graph_widget_) {
      graph_widget_->fit_to_window();
      return;
    }
  }
  if (map_widget_) map_widget_->fit_to_window();
}

void AtlasWidget::reset_layout() {
  restoring_filters_ = true;
  if (search_edit_) search_edit_->clear();
  undecided_only_ = false;
  show_mechanics_ = false;
  set_safe_share(false);
  set_animations_enabled(true);
  drawer_collapsed_ = false;
  drawer_tab_ = DrawerTab::Inspector;
  expanded_drawer_width_ = 430;
  view_mode_ = AtlasViewMode::Map;
  if (view_stack_) view_stack_->setCurrentIndex(0);
  if (drawer_container_) drawer_container_->show();
  if (main_splitter_) main_splitter_->setSizes({920, 430});
  restoring_filters_ = false;

  sync_toolbar_state();
  sync_drawer_tabs();
  if (map_widget_) {
    map_widget_->set_undecided_only(false);
    map_widget_->set_search_query({});
    map_widget_->set_changed_since_enabled(false);
    map_widget_->fit_to_window();
  }
  sync_graph_filters();
  if (graph_widget_) {
    graph_widget_->clear_highlighted_paths();
    graph_widget_->fit_to_window();
  }
  if (connection_panel_) {
    connection_panel_->set_show_mechanics(false);
    connection_panel_->clear_connection();
  }
  sync_connection_panel_visibility();
  if (changes_panel_) changes_panel_->reset_layout();
  if (decisions_panel_) {
    decisions_panel_->reset_layout();
    decisions_panel_->set_search_query({});
  }
  if (open_questions_panel_) {
    open_questions_panel_->clear_entity_focus();
    open_questions_panel_->set_search_query({});
  }
  if (docs_health_panel_) {
    docs_health_panel_->set_include_archive(false);
    docs_health_panel_->clear_entity_filter();
    docs_health_panel_->set_search_query({});
  }
  sort_gaps_by_missing_ = false;
  if (gaps_sort_missing_btn_) {
    gaps_sort_missing_btn_->blockSignals(true);
    gaps_sort_missing_btn_->setChecked(false);
    gaps_sort_missing_btn_->blockSignals(false);
  }
  if (retired_names_panel_) {
    retired_names_panel_->set_search_query({});
  }
  if (gaps_splitter_) gaps_splitter_->setSizes({120, 220, 200, 210});
  sync_map_change_highlights();
  refresh_directory();
  refresh_open_gaps();
  refresh_inspector(false);
}

// ===========================================================================
// Saved Views (#295): LayoutStore persistence, restore, deep links & notices
// ===========================================================================

}  // namespace rp::dashboard::atlas_shell
