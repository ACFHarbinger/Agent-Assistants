#include "screens/atlas/shell/atlas_screen_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

bool AtlasWidget::eventFilter(QObject* watched, QEvent* event) {
  if (watched == search_edit_ && event && event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (ke->key() == Qt::Key_Escape) {
      if (!search_edit_->text().isEmpty()) {
        search_edit_->clear();
      }
      focus_active_canvas();
      ke->accept();
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void AtlasWidget::restore_persisted_filters() {
  restoring_filters_ = true;
  const QString saved_view =
      rp::dashboard::common::LayoutStore::load_filter_string(kScreenId, "view", "map");
  view_mode_ = (saved_view.toLower() == "graph") ? AtlasViewMode::Graph : AtlasViewMode::Map;
  undecided_only_ =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, "undecided_only", false);
  // Roadmap Rule 4: Show GDD / Mechanics ALWAYS starts OFF on fresh launch.
  show_mechanics_ =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, "show_mechanics", false);
  safe_share_ =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, "safe_share", false);
  animations_enabled_ =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, "animations", true);
  const QString saved_search =
      rp::dashboard::common::LayoutStore::load_filter_string(kScreenId, "search", "");
  if (search_edit_) search_edit_->setText(saved_search);
  const bool saved_changed_since = rp::dashboard::common::LayoutStore::load_filter_bool(
      kScreenId, "changed_since_highlight", false);
  if (map_widget_) map_widget_->set_changed_since_enabled(saved_changed_since);
  restoring_filters_ = false;
}

void AtlasWidget::sync_toolbar_state() {
  const bool in_scene = is_in_placeholder_scene();
  if (map_view_btn_) map_view_btn_->setChecked(!in_scene && view_mode_ == AtlasViewMode::Map);
  if (graph_view_btn_) graph_view_btn_->setChecked(!in_scene && view_mode_ == AtlasViewMode::Graph);
  if (view_stack_ && !in_scene) {
    view_stack_->setCurrentIndex(view_mode_ == AtlasViewMode::Graph ? 1 : 0);
  }

  if (undecided_btn_) {
    QSignalBlocker b(undecided_btn_);
    undecided_btn_->setChecked(undecided_only_);
  }
  if (mechanics_btn_) {
    QSignalBlocker b(mechanics_btn_);
    mechanics_btn_->setChecked(show_mechanics_);
    mechanics_btn_->setText(show_mechanics_ ? QStringLiteral("GDD: ON")
                                            : QStringLiteral("GDD: OFF"));
  }
  if (safe_share_btn_) {
    QSignalBlocker b(safe_share_btn_);
    safe_share_btn_->setChecked(safe_share_);
    safe_share_btn_->setText(safe_share_ ? QStringLiteral("Safe Share: T0")
                                         : QStringLiteral("Safe Share: Off"));
  }
  if (motion_btn_) {
    QSignalBlocker b(motion_btn_);
    motion_btn_->setChecked(animations_enabled_);
    motion_btn_->setText(animations_enabled_ ? QStringLiteral("Motion: ON")
                                             : QStringLiteral("Motion: OFF"));
  }
  if (reopen_drawer_btn_) reopen_drawer_btn_->setVisible(drawer_collapsed_);
}

void AtlasWidget::sync_drawer_tabs() {
  const int idx = static_cast<int>(drawer_tab_);
  if (drawer_stack_) drawer_stack_->setCurrentIndex(idx);
  if (tab_inspector_btn_) tab_inspector_btn_->setChecked(drawer_tab_ == DrawerTab::Inspector);
  if (tab_directory_btn_) tab_directory_btn_->setChecked(drawer_tab_ == DrawerTab::Directory);
  if (tab_gaps_btn_) tab_gaps_btn_->setChecked(drawer_tab_ == DrawerTab::OpenGaps);
  if (tab_changes_btn_) tab_changes_btn_->setChecked(drawer_tab_ == DrawerTab::Changes);
  if (tab_decisions_btn_) tab_decisions_btn_->setChecked(drawer_tab_ == DrawerTab::Decisions);
  if (tab_timeline_btn_) tab_timeline_btn_->setChecked(drawer_tab_ == DrawerTab::Timeline);
}

void AtlasWidget::set_nudge_mode(bool on) {
  if (!workbench_) return;
  if (on) {
    if (view_mode_ != AtlasViewMode::Map) set_view_mode(AtlasViewMode::Map);
    if (drawer_collapsed_) set_drawer_collapsed(false);
  }
  workbench_->set_active(on);
  if (tools_nudge_act_) {
    QSignalBlocker b(tools_nudge_act_);
    tools_nudge_act_->setChecked(on);
  }
  if (nudge_status_btn_) {
    QSignalBlocker b(nudge_status_btn_);
    nudge_status_btn_->setChecked(on);
    nudge_status_btn_->setVisible(on || workbench_->pending_count() > 0);
  }
}

bool AtlasWidget::nudge_mode() const { return workbench_ && workbench_->active(); }

void AtlasWidget::open_poster_export_dialog() {
  if (!map_widget_) return;
  QString focus;
  if (!selected_id_.isEmpty()) {
    focus = selected_id_;
  } else if (map_widget_->view_state().zoom >= 1.8) {
    focus = QStringLiteral("detail");
  } else {
    focus = QStringLiteral("world");
  }
  rp::dashboard::atlas_tiles::AtlasPosterExportDialog dlg(map_widget_, pyramid_, repo_root_,
                                                          data_root_, focus, this);
  connect(&dlg, &rp::dashboard::atlas_tiles::AtlasPosterExportDialog::export_finished, this,
          [this](bool ok, const QString& saved_path, const QString& error) {
            if (!status_cb_) return;
            if (ok) {
              status_cb_(("Atlas poster saved: " + saved_path).toStdString());
            } else if (!error.isEmpty()) {
              status_cb_(("Atlas poster export failed: " + error).toStdString());
            }
          });
  dlg.exec();
}

CharacterSheetExportSnapshot AtlasWidget::capture_character_sheet_snapshot(
    const QString& char_id, bool force_safe_share) const {
  CharacterSheetExportSnapshot snap;
  const bool eff_safe = safe_share_ || force_safe_share;
  snap.safe_share = eff_safe;
  snap.show_mechanics = show_mechanics_;
  snap.base_font = font();

  const std::string cid = char_id.trimmed().toStdString();
  const std::string today = atlas::today().toString(Qt::ISODate).toStdString();
  const OpenQuestionsReport* oq_ptr = open_questions_loaded_ ? &open_questions_ : nullptr;
  if (!build_character_sheet_data(index_, cid, oq_ptr, today, eff_safe, show_mechanics_,
                                  snap.data)) {
    return snap;
  }

  const auto* ch = find_character(index_, cid);
  if (!ch || snap.data.portrait_state == PortraitVisualState::Missing) {
    return snap;
  }

  auto cache_key_for = [&](const QString& sz, bool safe_flag) {
    return QStringLiteral("%1|%2|safe=%3")
        .arg(QString::fromStdString(ch->id), sz, safe_flag ? "1" : "0");
  };

  if (snap.data.portrait_state == PortraitVisualState::SafeMasked) {
    // Rule 7 hard boundary: NEVER copy safe=0 pixels for above-T0 / unknown-tier portraits!
    QImage masked = portrait_cache_.value(cache_key_for(QStringLiteral("full"), true));
    if (masked.isNull()) {
      masked = portrait_cache_.value(cache_key_for(QStringLiteral("thumb"), true));
    }
    if (!masked.isNull()) {
      snap.portrait_image = masked;
      snap.portrait_is_server_mask = true;
    }
    return snap;
  }

  // NormalT0 or NormalHigherTier (when Safe Share is OFF).
  QImage img = portrait_cache_.value(cache_key_for(QStringLiteral("full"), false));
  if (img.isNull()) img = portrait_cache_.value(cache_key_for(QStringLiteral("thumb"), false));
  if (img.isNull() && snap.data.portrait_state == PortraitVisualState::NormalT0) {
    img = portrait_cache_.value(cache_key_for(QStringLiteral("full"), true));
  }
  if (img.isNull() && !ch->portrait.path.empty()) {
    const auto resolved = resolve_source_path(repo_root_, ch->portrait.path);
    if (resolved.ok && resolved.exists) {
      img.load(QString::fromStdString(resolved.absolute_path.string()));
    }
  }
  snap.portrait_image = img;
  return snap;
}

void AtlasWidget::open_character_sheet_export_dialog() {
  if (selection_kind_ != SelectionKind::Character || selected_id_.isEmpty()) {
    if (status_cb_) {
      status_cb_("Select a character in the Lore Atlas first to export a character sheet.");
    }
    return;
  }
  const CharacterSheetExportSnapshot snap = capture_character_sheet_snapshot(selected_id_);
  if (snap.data.id.empty()) {
    if (status_cb_) status_cb_("Could not prepare character sheet snapshot for current selection.");
    return;
  }
  AtlasCharacterSheetExportDialog dlg(snap, repo_root_, data_root_, this);
  connect(&dlg, &AtlasCharacterSheetExportDialog::export_finished, this,
          [this](bool ok, const QString& saved_path, const QString& error) {
            if (!status_cb_) return;
            if (ok) {
              status_cb_(("Atlas character sheet saved: " + saved_path).toStdString());
            } else if (!error.isEmpty()) {
              status_cb_(("Atlas character sheet export failed: " + error).toStdString());
            }
          });
  dlg.exec();
}

bool AtlasWidget::show_selected_in_cast() {
  if (!navigate_cb_ || selection_kind_ != SelectionKind::Character || selected_id_.isEmpty()) {
    return false;
  }
  rp::dashboard::NavigationRequest request;
  request.screen_id = "cast";
  request.params["who"] = selected_id_.toStdString();
  request.params["tab"] = "characters";
  navigate_cb_(request);
  return true;
}

bool AtlasWidget::show_in_cast_button_visible() const {
  return show_in_cast_btn_ && !show_in_cast_btn_->isHidden();
}

bool AtlasWidget::export_character_sheet_button_visible() const {
  return export_char_sheet_btn_ && !export_char_sheet_btn_->isHidden();
}

std::vector<CharacterSheetExportSnapshot> AtlasWidget::capture_cast_sheet_snapshots(
    const CastExportFilter& filter, bool force_safe_share) const {
  std::vector<CharacterSheetExportSnapshot> out;
  const auto matched = filter_cast_for_export(index_, filter);
  out.reserve(matched.size());
  for (const auto* ch : matched) {
    if (!ch) continue;
    auto snap =
        capture_character_sheet_snapshot(QString::fromStdString(ch->id), force_safe_share);
    if (!snap.data.id.empty()) {
      out.push_back(std::move(snap));
    }
  }
  return out;
}

void AtlasWidget::open_cast_export_dialog() {
  if (!index_loaded_ || index_.characters.empty()) {
    if (status_cb_) {
      status_cb_("Load the Lore Atlas index first to export cast sheets.");
    }
    return;
  }
  auto count_provider = [this](const CastExportFilter& filter) -> int {
    return static_cast<int>(filter_cast_for_export(index_, filter).size());
  };
  auto snapshot_provider = [this](const CastExportFilter& filter,
                                  bool force_safe_share) -> std::vector<CharacterSheetExportSnapshot> {
    return capture_cast_sheet_snapshots(filter, force_safe_share);
  };
  AtlasCastExportDialog dlg(std::move(count_provider), std::move(snapshot_provider), safe_share_,
                            show_mechanics_, repo_root_, data_root_, this);
  connect(&dlg, &AtlasCastExportDialog::export_finished, this,
          [this](const CastExportResult& res) {
            if (!status_cb_) return;
            if (res.ok) {
              status_cb_(QStringLiteral("Atlas cast export saved (%1 sheets + contact sheet): %2")
                             .arg(res.sheet_paths.size())
                             .arg(res.output_dir)
                             .toStdString());
            } else if (!res.error.isEmpty()) {
              status_cb_(("Atlas cast export: " + res.error).toStdString());
            }
          });
  dlg.exec();
}

void AtlasWidget::set_repo_root(std::filesystem::path repo_root) {
  // ca_dashboard's ScreenContext root is the Agent-Assistants checkout. The locked
  // plate, pins and region art are cited relative to the Rogue Play host.
  repo_root_ = host_repo_root(repo_root);
  if (map_widget_) map_widget_->set_repo_root(QString::fromStdString(repo_root_.string()));
  if (workbench_) workbench_->set_world_map_path(repo_root_ / rp::dashboard::atlas_tiles::kWorldMapRelPath);
#ifdef RP_ATLAS_HAS_GRAPH_3D
  if (auto* w = graph_3d_window()) w->set_repo_root(repo_root_);
#endif
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  if (auto* bw = building_viewer_window()) bw->set_repo_root(repo_root_);
#endif
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  if (scene_viewport_) scene_viewport_->set_repo_root(repo_root_);
#endif
  if (index_loaded_) {
    resolve_and_load_plate();
    refresh_inspector(false);
  }
}

void AtlasWidget::set_data_root(std::filesystem::path data_root) {
  data_root_ = std::move(data_root);
  if (map_widget_) map_widget_->set_data_root(QString::fromStdString(data_root_.string()));
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
  if (auto* bw = building_viewer_window()) bw->set_data_root(data_root_);
#endif
#ifdef RP_ATLAS_HAS_SCENE_VIEW
  if (scene_viewport_) scene_viewport_->set_data_root(data_root_);
#endif
}

void AtlasWidget::set_plate_path_override(const QString& path) {
  plate_path_override_ = path;
  if (index_loaded_) resolve_and_load_plate();
}

}  // namespace rp::dashboard::atlas_shell
