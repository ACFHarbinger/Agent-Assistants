// The sidebar's desks (core/nav_desks.hpp): the selector above the filter, the list a desk
// shows, and the walk over the sidebar's screens that serves both of its shapes.
#include "app/main_window_detail.hpp"

#include <QFrame>
#include <QSignalBlocker>
#include <QSize>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>

#include "core/nav_desks.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

using detail_main_window::kRoleScreenId;

QComboBox* MainWindow::build_desk_box(QWidget* parent) {
  desk_box_ = new QComboBox(parent);
  desk_box_->setObjectName(QStringLiteral("navDesk"));
  desk_box_->setAccessibleName(QStringLiteral("Sidebar desk"));
  desk_box_->setToolTip(QStringLiteral("Show the screens of one kind of work. The filter below, the command "
                                       "palette and next/previous screen reach every screen from any desk."));
  for (const std::string& id : desk_choices()) {
    desk_box_->addItem(QString::fromStdString(desk_label(id)), QString::fromStdString(id));
  }
  // The window shows the desk in force once it is built (apply_nav_desk), with or without a
  // settings store. activated(): the person's choice only, not a selection made from here.
  QObject::connect(desk_box_, &QComboBox::activated, this,
                   [this](int index) { set_nav_desk(desk_box_->itemData(index).toString().toStdString()); });
  return desk_box_;
}

void MainWindow::set_nav_desk(const std::string& desk) { apply_nav_desk(desk, true); }

void MainWindow::apply_nav_desk(const std::string& desk, bool persist) {
  const std::string next = is_desk_id(desk) ? desk : std::string(kAllDesk);
  if (desk_box_) {
    const QSignalBlocker block(desk_box_);
    desk_box_->setCurrentIndex(desk_box_->findData(QString::fromStdString(next)));
  }
  if (next == nav_desk_) return;
  nav_desk_ = next;
  if (nav_tree_) rebuild_nav_tree(nav_filter_ ? nav_filter_->text() : QString());
  if (persist && settings_) {
    settings_->set_string("ui.nav_desk", next);
    settings_->save();
  }
}

// A desk's list: the pinned screens, a line, then the desk's own, with no group above them.
void MainWindow::fill_desk_tree() {
  const auto& pinned = pinned_screens();
  bool own_begun = false;
  for (const std::string& id : desk_screens(nav_desk_, screen_order_)) {
    const ScreenDescriptor d = descriptor_for_id(id);
    if (d.id.empty()) continue;
    const bool own = std::find(pinned.begin(), pinned.end(), id) == pinned.end();
    if (own && !own_begun && nav_tree_->topLevelItemCount() > 0) {
      desk_rule_ = new QTreeWidgetItem(nav_tree_);
      desk_rule_->setFlags(Qt::NoItemFlags);  // the arrow keys step over it
      // Filled with the list's own colour, so that the row never shows the hover colour.
      auto* rule = new QFrame(nav_tree_);
      rule->setObjectName(QStringLiteral("navDeskRule"));
      auto* box = new QVBoxLayout(rule);
      auto* line = new QFrame(rule);
      line->setObjectName(QStringLiteral("navDeskRuleLine"));
      line->setFixedHeight(1);
      box->addWidget(line);
      ui::theme_gaps(rule, box, nullptr, {"space_sm", "space_xs"});
      nav_tree_->setItemWidget(desk_rule_, 0, rule);
    }
    own_begun = own_begun || own;
    auto* item = new QTreeWidgetItem(nav_tree_);
    item->setText(0, QString::fromStdString(d.label));
    item->setToolTip(0, QString::fromStdString(d.summary));
    item->setData(0, kRoleScreenId, QString::fromStdString(d.id));
  }
  size_desk_rule();
}

// The line's row is as tall as the line and the gap on each side of it, at any density.
void MainWindow::size_desk_rule() {
  if (desk_rule_) desk_rule_->setSizeHint(0, QSize(0, 2 * ui::theme_px(nav_tree_, "space_xs") + 1));
}

std::vector<QTreeWidgetItem*> MainWindow::nav_screen_items() const {
  std::vector<QTreeWidgetItem*> out;
  if (!nav_tree_) return out;
  for (int i = 0; i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* top = nav_tree_->topLevelItem(i);
    if (!top->data(0, kRoleScreenId).toString().isEmpty()) out.push_back(top);
    for (int j = 0; j < top->childCount(); ++j) {
      QTreeWidgetItem* child = top->child(j);
      if (!child->data(0, kRoleScreenId).toString().isEmpty()) out.push_back(child);
    }
  }
  return out;
}

}  // namespace rp::dashboard
