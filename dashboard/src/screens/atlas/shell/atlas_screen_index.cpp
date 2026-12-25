#include "screens/atlas/shell/atlas_screen_detail.hpp"

#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "screens/atlas/buildings/atlas_building_model.hpp"
#include "screens/atlas/scene/scene_models.hpp"
#endif

namespace rp::dashboard::atlas_shell {

#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
namespace {

// A preview can use a checkout newer than the running control server. Only a
// model override pointing at that checkout's own tree opts in. Keep server
// content and coordinates intact, even when the preview has an older revision.
std::string with_preview_sites(const std::filesystem::path& repo, const std::string& raw) {
  const auto models = atlas_buildings::resolve_models_override_root();
  std::error_code ec;
  if (repo.empty() || models.empty() ||
      !std::filesystem::equivalent(models, repo / "game/art/models/atlas", ec)) return raw;
  // Use the street viewer's flat and nested lookup on this checkout alone.
  atlas_scene::ModelRoots roots;
  roots.override_root = models;

  QFile file(QString::fromStdString((repo / "game/data/world_map/world_map.json").string()));
  if (!file.open(QIODevice::ReadOnly)) return raw;
  const auto world = QJsonDocument::fromJson(file.readAll()).object()["continent"].toObject();
  auto index = QJsonDocument::fromJson(QByteArray::fromStdString(raw)).object();
  const auto plate = index["plate"].toObject();
  const auto sha = plate["sha256"].toString();
  if (sha.size() != 64 || sha != world["plate_sha256"].toString() ||
      plate["size"].toArray().size() != 2 || plate["size"] != world["plate_size"]) return raw;

  QHash<QString, QJsonArray> local;
  for (const auto& region : world["regions"].toArray()) {
    const auto row = region.toObject();
    local.insert(row["id"].toString(), row["buildings"].toArray());
  }
  auto regions = index["regions"].toArray();
  QSet<QString> seen;
  for (const auto& region : std::as_const(regions)) {
    for (const auto& entry : region.toObject()["buildings"].toArray())
      seen.insert(entry.toObject()["id"].toString());
  }
  const auto single_name = [](const QString& name) {
    return !name.isEmpty() && name != "." && name != ".." &&
           !name.contains('/') && !name.contains('\\');
  };
  bool changed = false;
  for (qsizetype i = 0; i < regions.size(); ++i) {
    auto region = regions.at(i).toObject();
    const auto rid = region["id"].toString();
    if (!single_name(rid) || !local.contains(rid)) continue;
    auto sites = region["buildings"].toArray();
    const auto count = sites.size();
    for (const auto& site : local.value(rid)) {
      const auto obj = site.toObject();
      const auto id = obj["id"].toString();
      if (!single_name(id) || seen.contains(id)) continue;
      const auto uv = obj["world_uv"].toArray();
      if (uv.size() != 2 || uv[0].toDouble(-1) < 0 || uv[0].toDouble() > 1 ||
          uv[1].toDouble(-1) < 0 || uv[1].toDouble() > 1) continue;
      const auto mesh = atlas_scene::first_model_file_on_disk(rid.toStdString(), id.toStdString(), roots);
      if (mesh.file.empty()) continue;
      sites.append(site);
      seen.insert(id);
    }
    if (sites.size() != count) {
      region["buildings"] = sites;
      regions[i] = region;
      changed = true;
    }
  }
  if (!changed) return raw;
  index["regions"] = regions;
  return QJsonDocument(index).toJson(QJsonDocument::Compact).toStdString();
}

}  // namespace
#endif

void AtlasWidget::refresh_entity_changes() {
  if (!api_) {
    entity_changes_loading_ = false;
    entity_changes_error_ = QStringLiteral("Control API client not attached.");
    refresh_last_changed_row();
    emit entity_changes_load_completed(false);
    return;
  }

  entity_changes_loading_ = true;
  entity_changes_error_.clear();
  const uint64_t gen = ++changes_generation_;
  refresh_last_changed_row();

  api_->get_json(QStringLiteral("/lore/changes"), [this, gen](const rp::dashboard::ApiResponse& resp) {
    if (gen != changes_generation_) return;
    entity_changes_loading_ = false;
    const std::string raw(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
    if (!resp.ok || resp.status >= 400) {
      entity_changes_error_ = QString::fromStdString(
          format_changes_fetch_error(resp.status, resp.error.toStdString(), raw));
      refresh_last_changed_row();
      emit entity_changes_load_completed(false);
      return;
    }

    std::string parse_err;
    if (!load_entity_changes_json(raw, &parse_err)) {
      entity_changes_error_ = QStringLiteral("Invalid /lore/changes payload: %1")
                                  .arg(QString::fromStdString(parse_err));
      refresh_last_changed_row();
      emit entity_changes_load_completed(false);
      return;
    }
    emit entity_changes_load_completed(true);
  });
}

bool AtlasWidget::load_entity_changes_json(const std::string& json_text, std::string* error_out) {
  LoreEntityChangesFeed parsed;
  if (!parse_lore_entity_changes_json(json_text, parsed, error_out)) {
    return false;
  }
  entity_changes_ = std::move(parsed);
  entity_changes_loaded_ = true;
  entity_changes_loading_ = false;
  entity_changes_error_.clear();
  refresh_last_changed_row();
  return true;
}

void AtlasWidget::refresh_concordance() {
  if (!api_) {
    concordance_loading_ = false;
    concordance_loaded_ = false;
    concordance_error_ =
        QStringLiteral("Control API client not attached; cannot fetch /lore/concordance.");
    refresh_mentions_section();
    refresh_retired_names_panel();
    emit concordance_load_completed(false);
    return;
  }

  concordance_loading_ = true;
  concordance_error_.clear();
  const uint64_t gen = ++concordance_generation_;
  refresh_mentions_section();
  refresh_retired_names_panel();

  api_->get_json(QStringLiteral("/lore/concordance"),
                 [this, gen](const rp::dashboard::ApiResponse& resp) {
                   if (gen != concordance_generation_) return;
                   concordance_loading_ = false;
                   const std::string raw(resp.raw_body.constData(),
                                         static_cast<size_t>(resp.raw_body.size()));
                   if (!resp.ok || resp.status >= 400) {
                     concordance_loaded_ = false;
                     concordance_error_ = QString::fromStdString(
                         format_concordance_fetch_error(resp.status, resp.error.toStdString(), raw));
                     refresh_mentions_section();
                     refresh_retired_names_panel();
                     emit concordance_load_completed(false);
                     return;
                   }

                   std::string parse_err;
                   if (!load_concordance_json(raw, &parse_err)) {
                     concordance_loaded_ = false;
                     concordance_error_ = QStringLiteral("Invalid /lore/concordance payload: %1")
                                              .arg(QString::fromStdString(parse_err));
                     refresh_mentions_section();
                     refresh_retired_names_panel();
                     emit concordance_load_completed(false);
                     return;
                   }
                   emit concordance_load_completed(true);
                 });
}

bool AtlasWidget::load_concordance_json(const std::string& json_text, std::string* error_out) {
  LoreConcordance parsed;
  if (!parse_lore_concordance_json(json_text, parsed, error_out)) {
    return false;
  }
  concordance_ = std::move(parsed);
  concordance_loaded_ = true;
  concordance_loading_ = false;
  concordance_error_.clear();
  refresh_mentions_section();
  refresh_completeness_card();
  if (sort_gaps_by_missing_) refresh_open_gaps();
  refresh_retired_names_panel();
  return true;
}

void AtlasWidget::simulate_fetch_error(int http_status, const QString& message) {
  fetch_in_flight_ = false;
  ++fetch_generation_;
  const std::string msg = format_lore_fetch_error(http_status, message.toStdString(), "");
  status_strip_->set_error(QString::fromStdString(msg));
}

bool AtlasWidget::load_index_json(const std::string& json_text, std::string* error_out) {
  AtlasIndex parsed;
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  const auto snapshot = with_preview_sites(repo_root_, json_text);
#else
  const auto& snapshot = json_text;
#endif
  if (!parse_lore_index_json(snapshot, parsed, error_out)) {
    return false;
  }
  index_ = std::move(parsed);
  index_loaded_ = true;
  portrait_cache_.clear();
  ++portrait_generation_;

  if (index_.empty()) {
    status_strip_->set_empty(
        "Lore index is empty",
        "Check docs/design/bibles/lore_bible.md and game/data/world_map/world_map.json, then click Reload.");
  } else {
    status_strip_->clear();
  }

  apply_index_to_views();
  resolve_and_load_plate();
  refresh_directory();
  refresh_open_gaps();
  refresh_retired_names_panel();
  apply_pending_navigation();
  refresh_inspector(false);
  return true;
}

void AtlasWidget::apply_index_to_views() {
  if (map_widget_) {
    if (!map_widget_->set_index_json(index_.raw_json)) map_widget_->set_model({});
    if (workbench_ && workbench_->pending_count() == 0) map_widget_->clear_pin_uv_overrides();
    map_widget_->set_undecided_only(undecided_only_);
    map_widget_->set_search_query(search_query());
    sync_map_change_highlights();
  }
  if (graph_widget_) {
    graph_widget_->set_index(&index_);
    graph_widget_->set_filters(search_query(), undecided_only_, show_mechanics_);
  }
  if (connection_panel_) {
    connection_panel_->set_show_mechanics(show_mechanics_);
    connection_panel_->set_index(&index_);
    connection_panel_->set_selected_entity_hint(selected_id_);
  }
  sync_connection_panel_visibility();
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) {
    w->set_index(index_);
    w->set_filters(search_query(), undecided_only_, show_mechanics_);
    w->set_safe_share(safe_share_);
    w->set_selected_id(selected_id_);
  }
#endif
}

void AtlasWidget::sync_graph_filters() {
  const QString q = search_query();
  if (graph_widget_) graph_widget_->set_filters(q, undecided_only_, show_mechanics_);
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) {
    w->set_filters(q, undecided_only_, show_mechanics_);
  }
#endif
}

void AtlasWidget::sync_graph_selection() {
  if (graph_widget_) graph_widget_->set_selected_entity(selected_id_);
  if (connection_panel_) connection_panel_->set_selected_entity_hint(selected_id_);
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) {
    w->set_selected_id(selected_id_);
  }
#endif
}

void AtlasWidget::sync_connection_panel_visibility() {
  if (!connection_panel_) return;
  const bool show = (view_mode_ == AtlasViewMode::Graph) || connection_panel_->has_active_query();
  connection_panel_->setVisible(show);
}

void AtlasWidget::connect_entities(const QString& from_id, const QString& to_id,
                                   bool decided_only) {
  set_view_mode(AtlasViewMode::Graph);
  set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::Inspector);
  // Clear search/undecided filters that could hide the queried endpoints or decided edges.
  if (!search_query().isEmpty()) set_search_query({});
  if (undecided_only_) set_undecided_only(false);
  if (connection_panel_) {
    connection_panel_->set_endpoints(from_id, to_id, decided_only);
  }
  sync_connection_panel_visibility();
  if (inspector_scroll_ && inspector_scroll_->verticalScrollBar()) {
    inspector_scroll_->verticalScrollBar()->setValue(0);
  }
}

void AtlasWidget::clear_entity_connection() {
  if (connection_panel_) connection_panel_->clear_connection();
  if (graph_widget_) graph_widget_->clear_highlighted_paths();
  sync_connection_panel_visibility();
}

void AtlasWidget::open_connect_entities_dialog() {
  if (!index_loaded_ || index_.graph_nodes.empty()) {
    if (status_cb_) status_cb_("No §7 graph entities loaded yet.");
    return;
  }
  QString init_a = connection_panel_ ? connection_panel_->from_id() : QString{};
  QString init_b = connection_panel_ ? connection_panel_->to_id() : QString{};
  const bool init_dec = connection_panel_ && connection_panel_->decided_only();
  if (init_a.isEmpty() && !selected_id_.isEmpty()) {
    init_a = selected_id_;
  }
  AtlasConnectDialog dlg(index_, init_a, init_b, init_dec, this);
  if (dlg.exec() == QDialog::Accepted) {
    connect_entities(dlg.selected_from_id(), dlg.selected_to_id(), dlg.decided_only());
  }
}

void AtlasWidget::resolve_and_load_plate() {
  QString plate_file = plate_path_override_;
  std::string miss;
  if (plate_file.isEmpty() && !index_.plate.path.empty()) {
    const auto resolved = resolve_source_path(repo_root_, index_.plate.path);
    if (resolved.ok && resolved.exists) {
      plate_file = QString::fromStdString(resolved.absolute_path.string());
    } else if (resolved.ok && !resolved.absolute_path.empty()) {
      miss = "Locked map plate was not found: " + resolved.absolute_path.string();
    } else {
      miss = resolved.reason.empty() ? "Locked map plate was not found: " + index_.plate.path
                                     : resolved.reason;
    }
  } else if (plate_file.isEmpty()) {
    miss = "No locked map plate path in the lore index.";
  }
  if (!map_widget_) return;
  if (!plate_file.isEmpty()) {
    map_widget_->set_plate_path_async(plate_file);
    return;
  }
  map_widget_->report_plate_unavailable(index_.plate.width, index_.plate.height, index_.plate.sha256,
                                        miss);
}

void AtlasWidget::ensure_loaded() {
  const bool in_error =
      status_strip_ &&
      status_strip_->state() == rp::dashboard::common::ScreenStatusStrip::State::Error;
  if (!index_loaded_ || in_error) {
    if (fetch_in_flight_) {
      // The in-flight fetch often left before the server was listening. Retry
      // once it fails, instead of starting a second request on top of it.
      reload_after_inflight_ = true;
      return;
    }
    reload();
    return;
  }
  reload_after_inflight_ = false;
  if (map_widget_ && !map_widget_->plate_valid() && !map_widget_->plate_loading()) {
    resolve_and_load_plate();
  }
}

}  // namespace rp::dashboard::atlas_shell
