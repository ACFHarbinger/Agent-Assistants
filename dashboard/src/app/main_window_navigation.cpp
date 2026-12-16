#include "app/main_window_detail.hpp"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QSignalBlocker>
#include <QTreeWidgetItem>

#include <algorithm>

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

int MainWindow::visible_nav_item_count() const {
  int count = 0;
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    count += nav_tree_->topLevelItem(i)->childCount();
  }
  return count;
}

QString MainWindow::nav_item_text(const std::string& screen_id) const {
  if (!nav_tree_) return {};
  const QString target = QString::fromStdString(screen_id);
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      QTreeWidgetItem* child = group->child(j);
      if (child->data(0, kRoleScreenId).toString() == target) {
        return child->text(0);
      }
    }
  }
  return {};
}

void MainWindow::rebuild_nav_tree(const QString& query) {
  nav_tree_->clear();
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
  update_tasks_nav_badge();
  update_questions_nav_badge();
  sync_nav_selection(active_screen_id_);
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
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    if (!group) continue;
    for (int j = 0; j < group->childCount(); ++j) {
      QTreeWidgetItem* child = group->child(j);
      if (child && child->data(0, kRoleScreenId).toString() == target) {
        group->setExpanded(true);
        nav_tree_->clearSelection();
        nav_tree_->setCurrentItem(child);
        child->setSelected(true);
        nav_tree_->scrollToItem(child);
        return;
      }
    }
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
  if (!nav_tree_) return;
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      QTreeWidgetItem* child = group->child(j);
      if (child->data(0, kRoleScreenId).toString() == "tasks") {
        QFont f = child->font(0);
        if (tasks_unread_count_ > 0) {
          child->setText(0, QString("Tasks (%1)").arg(tasks_unread_count_));
          f.setBold(true);
          const QColor accent =
              (current_theme_ == "parchment") ? QColor("#b33b2e") : QColor("#f5b041");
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
  }
}

void MainWindow::update_questions_nav_badge() {
  if (!nav_tree_) return;
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = nav_tree_->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      QTreeWidgetItem* child = group->child(j);
      if (child->data(0, kRoleScreenId).toString() == "bus") {
        QFont f = child->font(0);
        if (questions_waiting_count_ > 0) {
          child->setText(0, QStringLiteral("Agent Bus & Questions (%1)").arg(questions_waiting_count_));
          f.setBold(true);
          const QColor accent =
              (current_theme_ == "parchment") ? QColor("#b33b2e") : QColor("#f5b041");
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
  }
}


}  // namespace rp::dashboard
