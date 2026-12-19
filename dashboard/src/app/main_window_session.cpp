#include "app/main_window.hpp"

#include <QLineEdit>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <algorithm>
#include <set>

#include "ui/frame/inspector_drawer.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard {

std::filesystem::path MainWindow::session_file_path() const {
  return session_state_file_path(data_root_, account_layout_ini_, settings_);
}

bool MainWindow::should_restore_screen_on_open(std::string_view screen_id) const {
  if (!loaded_session_.has_value()) return false;
  const SessionRestoreScope scope = effective_session_restore_scope(settings_);
  if (scope == SessionRestoreScope::kOff) return false;
  const std::string sid(screen_id);
  std::string screen_cat = descriptor_for_id(sid).group;
  if (screen_cat.empty()) {
    if (auto it = loaded_session_->screens.find(sid);
        it != loaded_session_->screens.end() && !it->second.category.empty()) {
      screen_cat = it->second.category;
    }
  }
  const std::string anchor_id = loaded_session_->active_screen_id;
  const std::string anchor_cat = !loaded_session_->active_category.empty()
                                     ? loaded_session_->active_category
                                     : descriptor_for_id(anchor_id).group;
  return screen_in_restore_scope(scope, sid, screen_cat, anchor_id, anchor_cat);
}

void MainWindow::apply_saved_screen_session(const std::string& screen_id, Screen* screen) const {
  if (!screen || !loaded_session_.has_value()) return;
  const auto it = loaded_session_->screens.find(screen_id);
  if (it == loaded_session_->screens.end()) return;
  const ScreenSessionEntry& entry = it->second;
  if (screen->uses_custom_session_state()) {
    if (!entry.custom_state.empty()) {
      screen->restore_session_state(entry.custom_state);
    }
    return;
  }
  if (!entry.widgets.empty()) {
    if (QWidget* w = screen->widget()) {
      restore_widget_tree_state(w, entry.widgets);
    }
  }
}

void MainWindow::init_session_restore() {
  screen_restore_predicate_token_ = common::LayoutStore::set_screen_restore_predicate(
      [this](std::string_view sid) { return should_restore_screen_on_open(sid); });

  const SessionRestoreScope scope = effective_session_restore_scope(settings_);
  if (scope == SessionRestoreScope::kOff) {
    loaded_session_.reset();
    return;
  }

  loaded_session_ = load_session_snapshot_file(session_file_path());
  if (!loaded_session_.has_value()) return;

  if (loaded_session_->active_category.empty() && !loaded_session_->active_screen_id.empty()) {
    loaded_session_->active_category = descriptor_for_id(loaded_session_->active_screen_id).group;
  }

  if (scope == SessionRestoreScope::kWholeApp) {
    if (nav_filter_ && !loaded_session_->nav_filter.empty()) {
      const QString saved_filter = QString::fromStdString(loaded_session_->nav_filter);
      {
        const QSignalBlocker block(nav_filter_);
        nav_filter_->setText(saved_filter);
      }
      rebuild_nav_tree(saved_filter);
    }
    if (nav_tree_ && !loaded_session_->collapsed_nav_groups.empty()) {
      const std::set<std::string> collapsed(loaded_session_->collapsed_nav_groups.begin(),
                                            loaded_session_->collapsed_nav_groups.end());
      for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
        if (QTreeWidgetItem* group = nav_tree_->topLevelItem(i)) {
          group->setExpanded(collapsed.count(group->text(0).toStdString()) == 0);
        }
      }
    }
    if (inspector_drawer_) {
      const int tab_idx = std::clamp(loaded_session_->inspector_drawer_tab, 0,
                                     ui::InspectorDrawer::kTabCount - 1);
      inspector_drawer_->set_active_tab(static_cast<ui::InspectorDrawer::DrawerTab>(tab_idx));
      inspector_drawer_->set_expanded(loaded_session_->inspector_drawer_expanded);
    }
  }
}

void MainWindow::restore_startup_navigation(const std::optional<NavigationRequest>& initial_nav) {
  if (initial_nav.has_value()) {
    if (!navigate_to(*initial_nav)) {
      navigate_to("overview");
    }
    return;
  }

  // ui.restore_last_screen (default on) reopens where the person was when session restore
  // is enabled; ui.startup_screen is the screen to start on otherwise, or when nothing was saved.
  const SessionRestoreScope scope = effective_session_restore_scope(settings_);
  const bool restore = (scope != SessionRestoreScope::kOff) &&
                       (!settings_ || settings_->get_bool("ui.restore_last_screen", true));
  const std::string startup = settings_ ? settings_->value("ui.startup_screen") : std::string();
  bool navigated = false;
  if (restore && loaded_session_.has_value()) {
    if (!loaded_session_->active_route.screen_id.empty()) {
      navigated = navigate_to(loaded_session_->active_route);
    } else if (!loaded_session_->active_screen_id.empty()) {
      navigated = navigate_to(loaded_session_->active_screen_id);
    }
  }
  if (!navigated && restore) {
    if (const auto saved_route = common::LayoutStore::load_last_route()) {
      navigated = navigate_to(*saved_route);
    }
  }
  if (!navigated && !startup.empty()) navigated = navigate_to(startup);
  if (!navigated && restore) {
    navigated = navigate_to(settings_ ? settings_->get_string("ui.last_screen", "overview")
                                      : std::string("overview"));
  }
  if (!navigated) navigate_to("overview");

  if (!loaded_session_.has_value() || loaded_session_->nav_history.empty()) return;
  const std::string anchor_id = loaded_session_->active_screen_id;
  const std::string anchor_cat = !loaded_session_->active_category.empty()
                                     ? loaded_session_->active_category
                                     : descriptor_for_id(anchor_id).group;
  if (scope == SessionRestoreScope::kWholeApp) {
    nav_history_ = loaded_session_->nav_history;
    nav_history_index_ = std::clamp(loaded_session_->nav_history_index, 0,
                                    static_cast<int>(nav_history_.size()) - 1);
    update_nav_history_buttons();
  } else if (scope == SessionRestoreScope::kCurrentCategory) {
    std::vector<NavigationRequest> filtered;
    int adjusted_index = -1;
    for (size_t i = 0; i < loaded_session_->nav_history.size(); ++i) {
      const auto& req = loaded_session_->nav_history[i];
      const std::string cat = descriptor_for_id(req.screen_id).group;
      if (!screen_in_restore_scope(scope, req.screen_id, cat, anchor_id, anchor_cat)) continue;
      if (static_cast<int>(i) == loaded_session_->nav_history_index) {
        adjusted_index = static_cast<int>(filtered.size());
      }
      filtered.push_back(req);
    }
    if (!filtered.empty()) {
      nav_history_ = std::move(filtered);
      nav_history_index_ = (adjusted_index >= 0) ? adjusted_index
                                                 : static_cast<int>(nav_history_.size()) - 1;
      update_nav_history_buttons();
    }
  }
}

void MainWindow::save_shutdown_session() {
  const SessionRestoreScope scope = effective_session_restore_scope(settings_);
  const auto path = session_file_path();

  if (scope == SessionRestoreScope::kOff) {
    remove_session_snapshot_file(path);
    common::LayoutStore::clear_screens_except([](std::string_view) { return false; });
    common::LayoutStore::save_nav_filter(QString());
    auto layout = common::LayoutStore::make_settings();
    layout->remove(QString::fromStdString(last_route_key()));
    layout->sync();
    if (settings_) {
      settings_->remove("extract.screen_session_v1");
      settings_->remove("ui.last_screen");
      settings_->save();
    }
    return;
  }

  AppSessionSnapshot snap;
  snap.active_screen_id = active_screen_id_;
  snap.active_category = descriptor_for_id(active_screen_id_).group;
  snap.active_route = active_route_;

  if (scope == SessionRestoreScope::kWholeApp) {
    snap.nav_history = nav_history_;
    snap.nav_history_index = nav_history_index_;
    snap.nav_filter = nav_filter_ ? nav_filter_->text().toStdString() : std::string{};
    if (nav_tree_) {
      for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
        if (QTreeWidgetItem* group = nav_tree_->topLevelItem(i)) {
          if (!group->isExpanded()) {
            snap.collapsed_nav_groups.push_back(group->text(0).toStdString());
          }
        }
      }
    }
    if (inspector_drawer_) {
      snap.inspector_drawer_expanded = inspector_drawer_->is_expanded();
      snap.inspector_drawer_tab = static_cast<int>(inspector_drawer_->active_tab());
    }
  } else if (scope == SessionRestoreScope::kCurrentCategory) {
    for (size_t i = 0; i < nav_history_.size(); ++i) {
      const auto& req = nav_history_[i];
      const std::string cat = descriptor_for_id(req.screen_id).group;
      if (!screen_in_restore_scope(scope, req.screen_id, cat, snap.active_screen_id,
                                   snap.active_category)) {
        continue;
      }
      if (static_cast<int>(i) == nav_history_index_) {
        snap.nav_history_index = static_cast<int>(snap.nav_history.size());
      }
      snap.nav_history.push_back(req);
    }
    if (!snap.nav_history.empty() && snap.nav_history_index < 0) {
      snap.nav_history_index = static_cast<int>(snap.nav_history.size()) - 1;
    }
    common::LayoutStore::save_nav_filter(QString());
  } else {
    if (!active_route_.screen_id.empty()) {
      snap.nav_history.push_back(active_route_);
      snap.nav_history_index = 0;
    }
    common::LayoutStore::save_nav_filter(QString());
  }

  // Carry forward previously saved state for unmaterialized screens still within scope.
  if (loaded_session_.has_value()) {
    for (const auto& [sid, entry] : loaded_session_->screens) {
      if (materialized_this_run_.count(sid) > 0) continue;
      const std::string cat = !entry.category.empty() ? entry.category : descriptor_for_id(sid).group;
      if (screen_in_restore_scope(scope, sid, cat, snap.active_screen_id, snap.active_category)) {
        ScreenSessionEntry kept = entry;
        kept.category = cat;
        snap.screens[sid] = std::move(kept);
      }
    }
  }

  // Capture live state for materialized screens within scope.
  for (const auto& [sid, scr] : screens_) {
    if (!scr) continue;
    const std::string cat = scr->descriptor().group;
    if (!screen_in_restore_scope(scope, sid, cat, snap.active_screen_id, snap.active_category)) {
      continue;
    }
    ScreenSessionEntry entry;
    entry.category = cat;
    if (scr->uses_custom_session_state()) {
      entry.custom_state = scr->save_session_state();
    } else if (QWidget* w = scr->widget()) {
      entry.widgets = capture_widget_tree_state(w);
    }
    if (!entry.custom_state.empty() || !entry.widgets.empty()) {
      snap.screens[sid] = std::move(entry);
    }
  }

  const std::string anchor_id = snap.active_screen_id;
  const std::string anchor_cat = snap.active_category;
  common::LayoutStore::clear_screens_except([this, scope, &anchor_id, &anchor_cat](std::string_view sid) {
    const std::string id(sid);
    return screen_in_restore_scope(scope, id, descriptor_for_id(id).group, anchor_id, anchor_cat);
  });

  if (settings_ &&
      !screen_in_restore_scope(scope, "extract", descriptor_for_id("extract").group, anchor_id,
                               anchor_cat)) {
    settings_->remove("extract.screen_session_v1");
    settings_->save();
  }

  save_session_snapshot_file(path, snap);
}

}  // namespace rp::dashboard
