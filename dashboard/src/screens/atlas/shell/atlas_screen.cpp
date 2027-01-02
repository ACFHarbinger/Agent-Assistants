#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

// Both controllers also emit motion_changed when automatic rotation changes.
// Only an actual change to the shared motion preference should propagate.
template <typename Controller>
void bind_motion(AtlasWidget* atlas, QWidget* window) {
  if (auto* controller = window->findChild<Controller*>()) {
    QObject::connect(controller, &Controller::motion_changed, atlas, [atlas, controller] {
      const bool enabled = !controller->reduced_motion();
      if (enabled != atlas->animations_enabled()) atlas->set_animations_enabled(enabled);
    });
  }
}

}  // namespace

AtlasWidget::AtlasWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  restore_persisted_filters();
  load_saved_views_from_store();
  rebuild_saved_views_menu();
  sync_toolbar_state();
  sync_drawer_tabs();
  refresh_inspector(false);
}

AtlasWidget::~AtlasWidget() {
  close_3d_graph_window();
  close_building_viewer();
}

void AtlasWidget::set_api_client(rp::dashboard::ApiClient* api) {
  api_ = api;
  if (changes_panel_) changes_panel_->set_api_client(api_);
  if (decisions_panel_) decisions_panel_->set_api_client(api_);
  if (timeline_panel_) timeline_panel_->set_api_client(api_);
  if (active_commit_diff_dialog_) active_commit_diff_dialog_->set_api_client(api_);
  if (map_widget_) map_widget_->set_api_client(api_);  // U4 pin portraits via /lore/portrait
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) w->set_api_client(api_);
#endif
}

void AtlasWidget::open_3d_graph_window() {
#ifdef RP_ATLAS_HAS_GRAPH_3D
  auto* w = graph_3d_window();
  if (!w) {
    // Strictly lazy on demand (Roadmap Rule 9): only allocate Qt Quick 3D when requested.
    w = new rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow(nullptr);
    w->setAttribute(Qt::WA_DeleteOnClose);
    graph_3d_window_ = w;

    w->set_api_client(api_);
    if (!repo_root_.empty()) w->set_repo_root(repo_root_);
    // Applying the index starts fetching portraits immediately.
    w->set_safe_share(safe_share_);
    w->set_reduced_motion(!animations_enabled_);
    if (index_loaded_) w->set_index(index_);
    w->set_filters(search_query(), undecided_only_, show_mechanics_);
    w->set_selected_id(selected_id_);
    bind_motion<rp::dashboard::atlas_graph_3d::Graph3DController>(this, w);
    if (auto* search = w->findChild<QLineEdit*>(QStringLiteral("atlasGraph3DSearch"))) {
      connect(search, &QLineEdit::textChanged, this, &AtlasWidget::set_search_query);
    }

    connect(w, &rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow::entity_selected, this,
            [this](const QString& id) {
              if (!id.isEmpty()) {
                on_graph_entity_clicked(id);
                return;
              }
              selection_kind_ = SelectionKind::None;
              selected_id_.clear();
              selected_building_region_id_.clear();
              close_causeway_cluster_list();
              sync_map_selection(false);
              sync_graph_selection();
              refresh_inspector(false);
              emit selection_changed({}, {});
            });
    connect(w, &rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow::jump_on_map_requested, this,
            [this, w](const QString& id) {
              const auto& layout = w->layout();
              const int i = find_node_3d_index(layout, id.toStdString());
              if (i < 0 || layout.nodes[static_cast<std::size_t>(i)].linked_region_id.empty()) return;
              set_view_mode(AtlasViewMode::Map);
              if (!select_character(id, true)) {
                select_pin(id, true);
              }
            });
    connect(w, &rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow::show_mechanics_toggled, this,
            [this](bool on) { set_show_mechanics(on); });
    connect(w, &rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow::undecided_only_toggled, this,
            [this](bool on) { set_undecided_only(on); });
    connect(w, &rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow::safe_share_toggled, this,
            [this](bool on) { set_safe_share(on); });
  }
  w->show();
  w->raise();
  w->activateWindow();
#else
  if (status_cb_) {
    status_cb_("3D Relationship Graph requires Qt Quick 3D (2D Relationship Graph remains active).");
  }
#endif
}

void AtlasWidget::close_3d_graph_window() {
  if (graph_3d_window_) {
    QWidget* w = graph_3d_window_.data();
    graph_3d_window_.clear();
    w->setAttribute(Qt::WA_DeleteOnClose, false);
    w->close();
    delete w;
  }
}

bool AtlasWidget::is_3d_graph_open() const {
  return graph_3d_window_ && graph_3d_window_->isVisible();
}

rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow* AtlasWidget::graph_3d_window() const {
#ifdef RP_ATLAS_HAS_GRAPH_3D
  return qobject_cast<rp::dashboard::atlas_graph_3d::AtlasGraph3DWindow*>(graph_3d_window_.data());
#else
  return nullptr;
#endif
}


void AtlasWidget::open_building_viewer(const QString& region_id, const QString& building_id) {
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  auto* w = building_viewer_window();
  if (!w) {
    // Strictly lazy on demand (Roadmap Rule 9): only allocate Qt Quick 3D when requested.
    w = new rp::dashboard::atlas_buildings::AtlasBuildingViewerWindow(nullptr);
    w->setAttribute(Qt::WA_DeleteOnClose);
    building_viewer_window_ = w;
    w->set_reduced_motion(!animations_enabled_);
    bind_motion<rp::dashboard::atlas_buildings::BuildingViewerController>(this, w);
    if (!data_root_.empty()) w->set_data_root(data_root_);
    if (!repo_root_.empty()) w->set_repo_root(repo_root_);
  }
  QString rtitle;
  QString pconf;
  QString cconf;
  if (const auto* r = find_region(index_, region_id.toStdString())) {
    rtitle = QString::fromStdString(r->title);
    pconf = QString::fromStdString(r->placement_confidence);
    cconf = QString::fromStdString(r->coord_confidence);
  }
  if (building_id.isEmpty()) {
    w->load_region(region_id, rtitle, pconf, cconf);
  } else {
    QString btitle;
    QString bpconf;
    QString bcconf;
    QString bsource;
    // The inspector can open a site while its map marker is hidden at world zoom.
    const auto site = find_building(index_, building_id.toStdString(), region_id.toStdString());
    if (const auto* b = site.building) {
      btitle = QString::fromStdString(b->title);
      bpconf = QString::fromStdString(b->placement_confidence);
      bcconf = QString::fromStdString(b->coord_confidence);
      if (!b->source.empty()) bsource = QString::fromStdString(format_source_summary(b->source));
    }
    w->open_building(region_id, building_id, rtitle, pconf, cconf, btitle, bpconf, bcconf,
                     bsource);
  }
  w->show();
  w->raise();
  w->activateWindow();
#else
  Q_UNUSED(region_id);
  Q_UNUSED(building_id);
  if (status_cb_) {
    status_cb_("3D Building Viewer requires Qt Quick 3D (Atlas map & inspector remain active).");
  }
#endif
}

void AtlasWidget::close_building_viewer() {
  if (building_viewer_window_) {
    QWidget* w = building_viewer_window_.data();
    building_viewer_window_.clear();
    w->setAttribute(Qt::WA_DeleteOnClose, false);
    w->close();
    delete w;
  }
}

bool AtlasWidget::is_building_viewer_open() const {
  return building_viewer_window_ && building_viewer_window_->isVisible();
}

rp::dashboard::atlas_buildings::AtlasBuildingViewerWindow* AtlasWidget::building_viewer_window()
    const {
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  return qobject_cast<rp::dashboard::atlas_buildings::AtlasBuildingViewerWindow*>(
      building_viewer_window_.data());
#else
  return nullptr;
#endif
}

void AtlasWidget::on_graph_entity_clicked(const QString& id) {
  if (select_character(id, true)) return;
  if (select_faction(id)) return;
  select_pin(id, true);
}

void AtlasWidget::enter_placeholder_scene(const QString& region_id, double u, double v,
                                          double zoom) {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  if (!scene_viewport_ || !view_stack_) return;
  QString region_name = region_id;
  if (map_widget_) {
    for (const auto& pin : map_widget_->model().pins) {
      if (pin.id == region_id.toStdString() && !pin.title.empty()) {
        region_name = QString::fromStdString(pin.title);
        break;
      }
    }
  }
  if (region_name == region_id) {
    if (const auto* r = find_region(index_, region_id.toStdString()); r && !r->title.empty()) {
      region_name = QString::fromStdString(r->title);
    }
  }
  scene_viewport_->enter_location(region_id, region_name, u, v, zoom);
  view_stack_->setCurrentWidget(scene_viewport_);
  sync_toolbar_state();
  scene_viewport_->setFocus();
  if (status_cb_) {
    status_cb_(("Entered placeholder scene: " + region_name).toStdString());
  }
#else
  (void)region_id;
  (void)u;
  (void)v;
  (void)zoom;
#endif
}

bool AtlasWidget::enter_street_view_for_selection() {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  if (selection_kind_ != SelectionKind::Region || selected_id_.isEmpty()) return false;
  const auto* r = find_region(index_, selected_id_.toStdString());
  if (!r) return false;
  const double u = r->has_uv ? std::clamp(r->world_u, 0.0, 1.0) : 0.5;
  const double v = r->has_uv ? std::clamp(r->world_v, 0.0, 1.0) : 0.5;
  enter_placeholder_scene(selected_id_, u, v, 7.5);
  return is_in_placeholder_scene();
#else
  return false;
#endif
}

void AtlasWidget::exit_placeholder_scene(double target_zoom) {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  if (!view_stack_ || !map_widget_) return;
  const double u = scene_viewport_ ? scene_viewport_->location_u() : 0.5;
  const double v = scene_viewport_ ? scene_viewport_->location_v() : 0.5;
  view_mode_ = AtlasViewMode::Map;
  view_stack_->setCurrentWidget(map_widget_);
  sync_toolbar_state();
  map_widget_->focus_uv_at(u, v, target_zoom, /*allow_animation=*/animations_enabled_);
  map_widget_->setFocus();
#else
  (void)target_zoom;
#endif
}

bool AtlasWidget::open_scene_deep_link(const QString& uri) {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  rp::dashboard::atlas_scene::SceneLocationLink link;
  if (!rp::dashboard::atlas_scene::parse_scene_deep_link(uri.toStdString(), link)) {
    return false;
  }
  if (!link.region_id.empty()) {
    select_pin(QString::fromStdString(link.region_id), false);
  }
  if (link.level == rp::dashboard::atlas_scene::AtlasZoomLevel::Scene && scene_viewport_ &&
      view_stack_) {
    QString region_name = QString::fromStdString(link.region_id);
    if (map_widget_) {
      for (const auto& pin : map_widget_->model().pins) {
        if (pin.id == link.region_id && !pin.title.empty()) {
          region_name = QString::fromStdString(pin.title);
          break;
        }
      }
    }
    scene_viewport_->apply_deep_link(link, region_name);
    view_stack_->setCurrentWidget(scene_viewport_);
    sync_toolbar_state();
    scene_viewport_->setFocus();
    return true;
  }
  if (map_widget_ && view_stack_) {
    view_mode_ = AtlasViewMode::Map;
    view_stack_->setCurrentWidget(map_widget_);
    sync_toolbar_state();
    map_widget_->focus_uv_at(link.u, link.v, link.zoom, /*allow_animation=*/false);
    return true;
  }
  return false;
#else
  (void)uri;
  return false;
#endif
}

bool AtlasWidget::is_in_placeholder_scene() const {
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  return scene_viewport_ != nullptr && view_stack_ != nullptr &&
         view_stack_->currentWidget() == scene_viewport_;
#else
  return false;
#endif
}

}  // namespace rp::dashboard::atlas_shell
