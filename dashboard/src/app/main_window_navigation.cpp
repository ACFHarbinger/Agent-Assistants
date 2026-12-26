#include "app/main_window_detail.hpp"
#include "app/pipeline_status_strip.hpp"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QSignalBlocker>
#include <QTreeWidgetItem>

#include <algorithm>

#include "core/nav_desks.hpp"
#include "core/nav_registry.hpp"
#include "core/url_policy.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard {

using detail_main_window::kRoleScreenId;

namespace {

constexpr size_t kMaxNavHistory = 100;

bool same_navigation_request(const NavigationRequest& a, const NavigationRequest& b) {
  return a.screen_id == b.screen_id && a.params == b.params;
}

}  // namespace

bool MainWindow::navigate_to(const std::string& uri_or_id) {
  return navigate_to(parse_navigation_uri(uri_or_id));
}

void MainWindow::cycle_screen(int delta) {
  if (screen_order_.empty() || delta == 0) return;
  const int n = static_cast<int>(screen_order_.size());
  int idx = 0;
  if (!active_screen_id_.empty()) {
    for (int i = 0; i < n; ++i) {
      if (screen_order_[static_cast<size_t>(i)] == active_screen_id_) {
        idx = i;
        break;
      }
    }
  }
  // Ask about unsaved changes once, not once for every screen the loop tries.
  const auto active = screens_.find(active_screen_id_);
  if (active != screens_.end() && !active->second->can_leave()) return;
  int next = idx % n;
  // Skip unknown ids; wrap at most once around the list.
  for (int step = 0; step < n; ++step) {
    next = (next + (delta > 0 ? 1 : -1) + n) % n;
    const std::string& id = screen_order_[static_cast<size_t>(next)];
    if (navigate_to(NavigationRequest{id, {}})) return;
  }
}

bool MainWindow::navigate_to(const NavigationRequest& request) {
  const bool directly_known =
      screens_.count(request.screen_id) > 0 || screen_factories_.count(request.screen_id) > 0;
  const std::string resolved_id =
      directly_known ? request.screen_id : resolve_screen_alias(request.screen_id);
  Screen* target = ensure_screen_materialized(resolved_id);
  if (!target) return false;

  if (!active_screen_id_.empty() && active_screen_id_ != resolved_id) {
    const auto prev = screens_.find(active_screen_id_);
    if (prev != screens_.end()) {
      if (!prev->second->can_leave()) {
        sync_nav_selection(active_screen_id_);
        return false;
      }
      prev->second->on_deactivated();
    }
  }

  active_screen_id_ = resolved_id;
  // The Job Queue is where the review queue is worked through: the strip keeps its count fresh.
  if (pipeline_strip_) pipeline_strip_->set_review_queue_watched(active_screen_id_ == "jobs");
  const ScreenDescriptor desc = target->descriptor();
  if (QWidget* w = target->widget()) {
    stack_->setCurrentWidget(w);
  }
  header_title_->setText(QString::fromStdString(desc.label));
  header_summary_->setText(QString::fromStdString(desc.summary));
  header_summary_->setVisible(!desc.summary.empty());
  place_task_tray();

  NavigationRequest normalized = request;
  normalized.screen_id = resolved_id;
  active_route_ = normalized;

  if (!navigating_history_) {
    const bool is_dup =
        nav_history_index_ >= 0 &&
        static_cast<size_t>(nav_history_index_) < nav_history_.size() &&
        same_navigation_request(nav_history_[static_cast<size_t>(nav_history_index_)], normalized);
    if (!is_dup) {
      if (nav_history_index_ + 1 < static_cast<int>(nav_history_.size())) {
        nav_history_.erase(nav_history_.begin() + nav_history_index_ + 1, nav_history_.end());
      }
      nav_history_.push_back(normalized);
      if (nav_history_.size() > kMaxNavHistory) {
        nav_history_.erase(nav_history_.begin());
      }
      nav_history_index_ = static_cast<int>(nav_history_.size()) - 1;
    }
  }
  update_nav_history_buttons();

  target->on_activated(normalized);

  common::LayoutStore::save_last_route(normalized);
  if (settings_) {
    settings_->set_string("ui.last_screen", resolved_id);
    settings_->save();
  }
  // The sidebar follows: a screen the open desk does not list shows the desk that lists it.
  // Reopening where the person was at the last close is no such jump: their desk stays.
  if (!restoring_startup_) {
    const std::string desk_before = nav_desk_;
    apply_nav_desk(desk_after_opening(nav_desk_, resolved_id), true);
    if (nav_desk_ != desk_before) announce_nav_desk();
  }
  sync_nav_selection(resolved_id);
  return true;
}

bool MainWindow::can_go_back() const {
  return nav_history_index_ > 0 && !nav_history_.empty();
}

bool MainWindow::can_go_forward() const {
  return nav_history_index_ >= 0 &&
         nav_history_index_ + 1 < static_cast<int>(nav_history_.size());
}

bool MainWindow::navigate_back() {
  if (!can_go_back()) return false;
  const int prev_idx = nav_history_index_;
  const int target_idx = nav_history_index_ - 1;
  const NavigationRequest req = nav_history_[static_cast<size_t>(target_idx)];
  nav_history_index_ = target_idx;
  navigating_history_ = true;
  const bool ok = navigate_to(req);
  navigating_history_ = false;
  if (!ok) {
    nav_history_index_ = prev_idx;
  }
  update_nav_history_buttons();
  return ok;
}

bool MainWindow::navigate_forward() {
  if (!can_go_forward()) return false;
  const int prev_idx = nav_history_index_;
  const int target_idx = nav_history_index_ + 1;
  const NavigationRequest req = nav_history_[static_cast<size_t>(target_idx)];
  nav_history_index_ = target_idx;
  navigating_history_ = true;
  const bool ok = navigate_to(req);
  navigating_history_ = false;
  if (!ok) {
    nav_history_index_ = prev_idx;
  }
  update_nav_history_buttons();
  return ok;
}

void MainWindow::update_nav_history_buttons() {
  if (nav_back_btn_) nav_back_btn_->setEnabled(can_go_back());
  if (nav_forward_btn_) nav_forward_btn_->setEnabled(can_go_forward());
}

void MainWindow::set_sidebar_collapsed(bool collapsed) {
  apply_sidebar_collapsed(collapsed, true);
}

void MainWindow::apply_sidebar_collapsed(bool collapsed, bool persist) {
  if (sidebar_) {
    if (collapsed && !sidebar_->isHidden() && main_splitter_) {
      const QList<int> sizes = main_splitter_->sizes();
      if (!sizes.isEmpty() && sizes[0] >= 120) {
        last_sidebar_width_ = sizes[0];
      }
    }
    sidebar_->setVisible(!collapsed);
    if (!collapsed && main_splitter_) {
      const QList<int> sizes = main_splitter_->sizes();
      if (sizes.size() >= 2 && sizes[0] < 120) {
        const int total = std::max(width(), sizes[0] + sizes[1]);
        const int side_w = std::clamp(last_sidebar_width_, 160, 320);
        main_splitter_->setSizes({side_w, std::max(320, total - side_w)});
      }
    }
  }
  sidebar_collapsed_ = collapsed;
  if (sidebar_toggle_btn_) {
    sidebar_toggle_btn_->setToolTip(collapsed ? QStringLiteral("Show sidebar (Ctrl+B)")
                                              : QStringLiteral("Hide sidebar (Ctrl+B)"));
  }
  if (persist && settings_) {
    settings_->set_bool("ui.sidebar_collapsed", sidebar_collapsed_);
    settings_->save();
  }
  place_task_tray();
  place_toast_overlay();
}

void MainWindow::activate_from_external(const QString& video_path, const QString& screen_uri) {
  if (isMinimized()) {
    showNormal();
  }
  show();
  raise();
  activateWindow();

  if (!video_path.isEmpty()) {
    if (navigate_to(NavigationRequest{"extract", {{"video", video_path.toStdString()}}})) {
      footer_status_->setText("Opened video in existing dashboard window");
    }
  } else if (!screen_uri.isEmpty()) {
    navigate_to(screen_uri.toStdString());
  }
}

Screen* MainWindow::screen_by_id(const std::string& id) const {
  const bool directly_known = screens_.count(id) > 0 || screen_factories_.count(id) > 0;
  const std::string resolved_id = directly_known ? id : resolve_screen_alias(id);
  return ensure_screen_materialized(resolved_id);
}

void MainWindow::set_nav_filter(const QString& query) {
  if (nav_filter_) nav_filter_->setText(query);
}

int MainWindow::visible_nav_item_count() const { return static_cast<int>(nav_screen_items().size()); }

QString MainWindow::nav_item_text(const std::string& screen_id) const {
  const QString target = QString::fromStdString(screen_id);
  for (const QTreeWidgetItem* item : nav_screen_items()) {
    if (item->data(0, kRoleScreenId).toString() == target) return item->text(0);
  }
  return {};
}

// With a desk open and no filter text the sidebar is that desk's list. Filter text searches
// every screen, under the groups, from any desk.
void MainWindow::rebuild_nav_tree(const QString& query) {
  if (plain_groups_showing_) folded_groups_ = folded_nav_groups();
  nav_tree_->clear();
  const bool desk_list = nav_desk_ != kAllDesk && query.isEmpty();
  plain_groups_showing_ = nav_desk_ == kAllDesk && query.isEmpty();
  nav_tree_->setRootIsDecorated(!desk_list);
  if (desk_list) {
    fill_desk_tree();
    update_tasks_nav_badge();
    update_questions_nav_badge();
    sync_nav_selection(active_screen_id_);
    return;
  }
  std::vector<ScreenDescriptor> all;
  all.reserve(screen_order_.size());
  for (const auto& id : screen_order_) {
    const ScreenDescriptor d = descriptor_for_id(id);
    if (!d.id.empty()) all.push_back(d);
  }
  const auto filtered = filter_screens(all, query.toStdString());

  std::vector<std::string> groups = default_nav_groups();
  for (const auto& d : filtered) {
    if (std::find(groups.begin(), groups.end(), d.group) == groups.end()) {
      groups.push_back(d.group);
    }
  }

  for (const auto& group : groups) {
    QTreeWidgetItem* group_item = nullptr;
    for (const auto& d : filtered) {
      if (d.group != group) continue;
      if (!group_item) {
        group_item = new QTreeWidgetItem(nav_tree_);
        group_item->setText(0, QString::fromStdString(group));
        group_item->setFlags(Qt::ItemIsEnabled);
      }
      auto* child = new QTreeWidgetItem(group_item);
      child->setText(0, QString::fromStdString(d.label));
      child->setToolTip(0, QString::fromStdString(d.summary));
      child->setData(0, kRoleScreenId, QString::fromStdString(d.id));
    }
    if (group_item) {
      group_item->setExpanded(true);
    }
  }
  if (plain_groups_showing_) fold_nav_groups();  // what a search finds stays unfolded
  update_tasks_nav_badge();
  update_questions_nav_badge();
  sync_nav_selection(active_screen_id_);
}

// The folded groups of the list that is showing.
std::vector<std::string> MainWindow::folded_nav_groups() const {
  std::vector<std::string> out;
  for (int i = 0; nav_tree_ && i < nav_tree_->topLevelItemCount(); ++i) {
    const QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    if (!group->isExpanded()) out.push_back(group->text(0).toStdString());
  }
  return out;
}

void MainWindow::fold_nav_groups() {
  for (int i = 0; nav_tree_ && i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    const std::string name = group->text(0).toStdString();
    group->setExpanded(std::find(folded_groups_.begin(), folded_groups_.end(), name) == folded_groups_.end());
  }
}

void MainWindow::sync_nav_selection(const std::string& screen_id) {
  if (!nav_tree_) return;
  const QSignalBlocker blocker(nav_tree_);
  if (screen_id.empty()) {
    nav_tree_->setCurrentItem(nullptr);
    nav_tree_->clearSelection();
    return;
  }
  const QString target = QString::fromStdString(screen_id);
  for (QTreeWidgetItem* item : nav_screen_items()) {
    if (item->data(0, kRoleScreenId).toString() != target) continue;
    if (item->parent()) item->parent()->setExpanded(true);
    nav_tree_->clearSelection();
    nav_tree_->setCurrentItem(item);
    item->setSelected(true);
    nav_tree_->scrollToItem(item);
    return;
  }
  nav_tree_->setCurrentItem(nullptr);
  nav_tree_->clearSelection();
}

std::string MainWindow::selected_nav_screen_id() const {
  if (!nav_tree_) return {};
  QTreeWidgetItem* cur = nav_tree_->currentItem();
  if (!cur) return {};
  return cur->data(0, kRoleScreenId).toString().toStdString();
}

void MainWindow::update_tasks_nav_badge() {
  for (QTreeWidgetItem* child : nav_screen_items()) {
    if (child->data(0, kRoleScreenId).toString() != "tasks") continue;
    QFont f = child->font(0);
    if (tasks_unread_count_ > 0) {
      child->setText(0, QString("Tasks (%1)").arg(tasks_unread_count_));
      f.setBold(true);
      const QColor accent = (current_theme_ == "parchment") ? QColor("#b33b2e") : QColor("#f5b041");
      child->setForeground(0, QBrush(accent));
    } else {
      child->setText(0, "Tasks");
      f.setBold(false);
      child->setData(0, Qt::ForegroundRole, QVariant());
    }
    child->setFont(0, f);
    return;
  }
}

void MainWindow::update_questions_nav_badge() {
  for (QTreeWidgetItem* child : nav_screen_items()) {
    if (child->data(0, kRoleScreenId).toString() != "bus") continue;
    QFont f = child->font(0);
    if (questions_waiting_count_ > 0) {
      child->setText(0, QStringLiteral("Agent Bus & Questions (%1)").arg(questions_waiting_count_));
      f.setBold(true);
      const QColor accent = (current_theme_ == "parchment") ? QColor("#b33b2e") : QColor("#f5b041");
      child->setForeground(0, QBrush(accent));
    } else {
      child->setText(0, QStringLiteral("Agent Bus & Questions"));
      f.setBold(false);
      child->setData(0, Qt::ForegroundRole, QVariant());
    }
    child->setFont(0, f);
    return;
  }
}


}  // namespace rp::dashboard
