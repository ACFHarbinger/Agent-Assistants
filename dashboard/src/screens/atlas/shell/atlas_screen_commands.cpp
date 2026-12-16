#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

AtlasScreen::AtlasScreen(QWidget* parent) : widget_(new AtlasWidget(parent)) {}

rp::dashboard::ScreenDescriptor AtlasScreen::descriptor() const {
  return {"atlas", "Atlas", "Command & Telemetry",
          "Interactive lore world map, §7 relationship graph, portraits, and cited canon inspector"};
}

void AtlasScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
  if (!ctx.repo_root.empty()) {
    widget_->set_repo_root(std::filesystem::path(ctx.repo_root));
  }
  if (!ctx.data_root.empty()) {
    widget_->set_data_root(std::filesystem::path(ctx.data_root));
  }
  widget_->set_navigate_callback(ctx.navigate);
  widget_->set_status_callback(ctx.set_status);
}

void AtlasScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  widget_->apply_navigation(request);
  if (request.params.count("level") > 0 || request.params.count("cam") > 0) {
    std::string qs;
    for (const auto& [k, v] : request.params) {
      if (!qs.empty()) qs.push_back('&');
      qs += k + "=" + v;
    }
    widget_->open_scene_deep_link(QString::fromStdString("rogueplay://atlas/scene?" + qs));
  }
  widget_->ensure_loaded();
}

std::vector<rp::dashboard::ScreenCommand> AtlasScreen::commands() {
  std::vector<rp::dashboard::ScreenCommand> out;
  out.push_back({"atlas.nudge", "Toggle pin nudge workbench", "Atlas", "N",
                 "atlas nudge pins move world_map workbench",
                 [this]() { widget_->set_nudge_mode(!widget_->nudge_mode()); }});
  out.push_back({"atlas.view.toggle", "Switch Map / 2D Relationship Graph", "Atlas", "M",
                 "atlas map graph view switch", [this]() {
                   widget_->set_view_mode(widget_->view_mode() == AtlasViewMode::Map
                                              ? AtlasViewMode::Graph
                                              : AtlasViewMode::Map);
                 }});
  out.push_back({"atlas.graph.connect", "Connect two entities… (How are they connected?)", "Atlas",
                 "", "atlas connect path how are they connected shortest hops graph relationship",
                 [this]() { widget_->open_connect_entities_dialog(); }});
  if (widget_->connection_panel() && widget_->connection_panel()->has_active_query()) {
    out.push_back({"atlas.graph.connect.clear", "Clear Graph Path Highlight", "Atlas", "",
                   "atlas clear path connect highlight graph",
                   [this]() { widget_->clear_entity_connection(); }});
  }
  out.push_back({"atlas.graph3d.open", "Open 3D Relationship Graph (Pop-out)", "Atlas", "Shift+M",
                 "atlas 3d relationship graph popout quick3d window",
                 [this]() { widget_->open_3d_graph_window(); }});
  out.push_back({"atlas.buildings.open", "Inspect Region 3D Buildings (glTF)", "Atlas", "Shift+B",
                 "atlas 3d buildings gltf glb model viewer quick3d",
                 [this]() {
                   if (widget_->selection_kind() == SelectionKind::Building &&
                       !widget_->selected_building_region_id().isEmpty()) {
                     widget_->open_building_viewer(widget_->selected_building_region_id(),
                                                   widget_->selected_id());
                     return;
                   }
                   const QString rid =
                       (widget_->selection_kind() == SelectionKind::Region &&
                        !widget_->selected_id().isEmpty())
                           ? widget_->selected_id()
                           : QStringLiteral("iron_conservatory");
                   widget_->open_building_viewer(rid);
                 }});
  out.push_back({"atlas.filter.undecided", "Toggle Undecided Only", "Atlas", "U",
                 "atlas undecided inferred drafted open filter",
                 [this]() { widget_->set_undecided_only(!widget_->undecided_only()); }});
  out.push_back({"atlas.filter.mechanics", "Toggle Show GDD / Mechanics", "Atlas", "G",
                 "atlas mechanics gdd rules toggle",
                 [this]() { widget_->set_show_mechanics(!widget_->show_mechanics()); }});
  out.push_back({"atlas.safe_share", "Toggle Safe Share (T0 Portrait Mask)", "Atlas", "",
                 "atlas safe share mask tier t0 portrait",
                 [this]() { widget_->set_safe_share(!widget_->safe_share()); }});
  out.push_back({"atlas.motion", "Toggle Animations (Reduce Motion)", "Atlas", "",
                 "atlas motion animation reduce off toggle",
                 [this]() { widget_->set_animations_enabled(!widget_->animations_enabled()); }});
  out.push_back({"atlas.search.focus", "Focus Atlas Search", "Atlas", "/",
                 "atlas search filter find query focus",
                 [this]() { widget_->focus_search(); }});
  out.push_back({"atlas.street_view.enter", "Enter Street View (Selected Region)", "Atlas", "",
                 "atlas street view 3d scene explore walk orbit region",
                 [this]() { widget_->enter_street_view_for_selection(); }});
  out.push_back({"atlas.drawer.toggle", "Toggle Inspector Drawer", "Atlas", "\\",
                 "atlas drawer collapse expand inspector sidebar",
                 [this]() { widget_->set_drawer_collapsed(!widget_->drawer_collapsed()); }});
  out.push_back({"atlas.drawer.gaps", "Show Open Gaps Tab", "Atlas", "",
                 "atlas open gaps missing portrait undecided", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::OpenGaps);
                 }});
  out.push_back({"atlas.gaps.sort_missing", "Toggle Gaps Tab: Sort by Most Missing", "Atlas", "",
                 "atlas gaps sort most missing completeness checklist whats missing", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::OpenGaps);
                   widget_->set_gaps_sort_by_missing(!widget_->gaps_sort_by_missing());
                 }});
  out.push_back({"atlas.drawer.changes", "Show Recent Lore Changes Tab", "Atlas", "",
                 "atlas recent lore changes git history feed commits", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::Changes);
                 }});
  out.push_back({"atlas.drawer.decisions", "Show Canon Decisions Ledger Tab", "Atlas", "",
                 "atlas canon decisions ledger overseer rules superseded", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::Decisions);
                 }});
  out.push_back({"atlas.map.changed_since", "Toggle Map 'Changed Since' Highlight", "Atlas", "",
                 "atlas changed since highlight ring glow commits diff map", [this]() {
                   widget_->set_view_mode(AtlasViewMode::Map);
                   if (auto* mw = widget_->map_widget()) {
                     mw->set_changed_since_enabled(!mw->changed_since_enabled());
                   }
                 }});
  out.push_back({"atlas.open_source", "Open Source for Current Selection", "Atlas", "O",
                 "atlas open source markdown citation",
                 [this]() { widget_->open_selected_source(true); }});
  out.push_back({"atlas.causeway", "Open Causeway Island (3) Site List", "Atlas", "",
                 "atlas causeway conservatory gallery annex cluster", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::Inspector);
                   widget_->open_causeway_cluster_list();
                 }});
  out.push_back({"atlas.export_poster", "Export Map View as Poster…", "Atlas", "",
                 "atlas export poster png 2x 4x highres safe share", [this]() {
                   widget_->set_view_mode(AtlasViewMode::Map);
                   widget_->open_poster_export_dialog();
                 }});
  out.push_back({"atlas.export_char_sheet", "Export Character Sheet (PNG)…", "Atlas", "",
                 "atlas export character sheet card png portrait safe share", [this]() {
                   widget_->set_drawer_collapsed(false);
                   widget_->set_drawer_tab(DrawerTab::Inspector);
                   widget_->open_character_sheet_export_dialog();
                 }});
  out.push_back({"atlas.show_in_cast", "Show Selected Character in Cast", "Atlas", "",
                 "atlas cast statistics profile character look-alikes",
                 [this]() { widget_->show_selected_in_cast(); }});
  out.push_back({"atlas.export_cast_sheets", "Export Cast Sheets & Contact Sheet…", "Atlas", "",
                 "atlas export cast sheets contact sheet batch png squad kind safe share",
                 [this]() { widget_->open_cast_export_dialog(); }});
  out.push_back({"atlas.reload", "Reload Lore Index", "Atlas", "F5", "atlas reload refresh lore",
                 [this]() { widget_->reload(); }});
  out.push_back({"atlas.views.save", "Save Current Atlas View…", "Atlas — Views", "",
                 "atlas save view bookmark snapshot deep link",
                 [this]() { widget_->open_saved_views_dialog(true); }});
  out.push_back({"atlas.views.manage", "Manage Saved Atlas Views…", "Atlas — Views", "",
                 "atlas saved views rename delete copy link manage",
                 [this]() { widget_->open_saved_views_dialog(false); }});

  widget_->reload_saved_views();
  const auto views_copy = widget_->saved_views();
  for (std::size_t i = 0; i < views_copy.size(); ++i) {
    const auto& v = views_copy[i];
    const QString qname = QString::fromStdString(v.name);
    const std::string summary = format_saved_view_summary(v);
    out.push_back({"atlas.view.saved." + std::to_string(i), "Go to view: " + v.name,
                   "Atlas — Views", "",
                   "atlas go to view saved bookmark " + v.name + " " + summary,
                   [this, qname]() { widget_->open_saved_view(qname); }});
  }

  for (const auto& r : widget_->index().regions) {
    std::string kw = "atlas pin map region " + r.id;
    for (const auto& a : r.aliases) kw += " " + a;
    const QString rid = QString::fromStdString(r.id);
    out.push_back({"atlas.pin." + r.id, "Go to Pin: " + r.title, "Atlas — Pins", "", std::move(kw),
                   [this, rid]() {
                     widget_->set_view_mode(AtlasViewMode::Map);
                     widget_->select_pin(rid, true);
                   }});
  }

  for (const auto& ch : widget_->index().characters) {
    std::string kw = "atlas character who lore " + ch.id + " " + ch.kind;
    for (const auto& a : ch.aliases) kw += " " + a;
    const QString cid = QString::fromStdString(ch.id);
    out.push_back({"atlas.who." + ch.id, "Go to Character: " + ch.name, "Atlas — Characters", "",
                   std::move(kw), [this, cid]() { widget_->select_character(cid, true); }});
  }

  // Muted Ctrl+K retired-name hits (#320): jump to the current live entity without ever
  // resolving as a live alias.
  for (const auto& hit : build_retired_name_commands(widget_->index())) {
    if (hit.former_of_id.empty() || hit.current_entity_kind.empty()) continue;
    const QString tid = QString::fromStdString(hit.former_of_id);
    const std::string tkind = hit.current_entity_kind;
    out.push_back({"atlas.retired." + retired_name_slug(hit.retired_name), hit.command_label,
                   "Atlas — Retired", "", hit.command_keywords, [this, tid, tkind]() {
                     if (tkind == "character") {
                       widget_->select_character(tid, true);
                     } else if (tkind == "region") {
                       widget_->set_view_mode(AtlasViewMode::Map);
                       widget_->select_pin(tid, true);
                     } else if (tkind == "faction") {
                       widget_->select_faction(tid);
                     }
                   }});
  }

  // Dynamic Ctrl+K "Connect X and Y" commands (#313).
  // For compact §7 graphs (<= 32 nodes), expose every unordered pair so typing
  // "Connect Scarlett and Thalassa" works from any selection state. For larger graphs,
  // expose pairs anchored on the currently selected entity alongside the Connect dialog.
  const auto& gnodes = widget_->index().graph_nodes;
  if (gnodes.size() >= 2) {
    std::vector<std::pair<std::string, std::string>> sorted_nodes;
    sorted_nodes.reserve(gnodes.size());
    for (const auto& n : gnodes) {
      sorted_nodes.emplace_back(n.id, rp::dashboard::atlas_graph::graph_node_display(
                                          widget_->index(), n.id));
    }
    std::sort(sorted_nodes.begin(), sorted_nodes.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });

    auto push_connect_pair = [&](const std::pair<std::string, std::string>& a,
                                 const std::pair<std::string, std::string>& b) {
      const QString aid = QString::fromStdString(a.first);
      const QString bid = QString::fromStdString(b.first);
      const std::string cid = "atlas.connect." + a.first + "." + b.first;
      const std::string title = "Connect " + a.second + " and " + b.second;
      const std::string kw = "atlas connect path how are they connected graph " + a.first + " " +
                             b.first + " " + b.second + " and " + a.second;
      out.push_back({cid, title, "Atlas — Connect", "", kw,
                     [this, aid, bid]() { widget_->connect_entities(aid, bid, false); }});
    };

    if (sorted_nodes.size() <= 32) {
      for (std::size_t i = 0; i < sorted_nodes.size(); ++i) {
        for (std::size_t j = i + 1; j < sorted_nodes.size(); ++j) {
          push_connect_pair(sorted_nodes[i], sorted_nodes[j]);
        }
      }
    } else {
      const std::string sel = widget_->selected_id().toStdString();
      for (const auto& a : sorted_nodes) {
        if (a.first != sel) continue;
        for (const auto& b : sorted_nodes) {
          if (b.first != sel) push_connect_pair(a, b);
        }
        break;
      }
    }
  }

  return out;
}

std::vector<rp::dashboard::ShortcutHint> AtlasScreen::shortcuts() const {
  return {
      {"/", "Focus Atlas search box (Esc clears search and returns to canvas)", "Search"},
      {"M", "Switch between World Map and 2D §7 Relationship Graph", "View"},
      {"Shift+M", "Open §7 Relationship Graph in an independent 3D pop-out window", "View"},
      {"Shift+B", "Inspect local 3D glTF building models for the selected Region", "View"},
      {"\\", "Toggle right Inspector drawer (collapse / expand)", "Inspector"},
      {"O", "Open cited markdown source for current selection (read-only)", "Inspector"},
      {"U", "Toggle Undecided-Only filter (inferred / drafted / open)", "Filters"},
      {"G", "Toggle Show GDD / Mechanics (off by default)", "Filters"},
      {"F5", "Reload /lore/index from control server", "Data"},
      {"+ / - / 0 / Home", "Zoom in / Zoom out / Fit map to viewport", "Map"},
      {"Arrow keys / WASD", "Pan map canvas smoothly (or nudge selected pin in Nudge mode)", "Map"},
      {"Esc", "Close Layers popover or clear map selection (or clear search box)", "Map"},
      {"N", "Nudge pins: drag or arrow keys, preview the world_map.json diff", "Map"},
  };
}

void AtlasScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout();
}

}  // namespace rp::dashboard::atlas_shell
