// The sidebar's desks (core/nav_desks.hpp): the selector above the filter, the list a desk
// shows, and the walk over the sidebar's screens that serves both of its shapes.
#include "app/main_window_detail.hpp"

#include <QAccessible>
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
      auto* rule_row = new QTreeWidgetItem(nav_tree_);
      rule_row->setFlags(Qt::NoItemFlags);  // the arrow keys step over it
      // Filled with the list's own colour, so that the row never shows the hover colour.
      auto* rule = new QFrame(nav_tree_);
      rule->setObjectName(QStringLiteral("navDeskRule"));
      auto* box = new QVBoxLayout(rule);
      auto* line = new QFrame(rule);
      line->setObjectName(QStringLiteral("navDeskRuleLine"));
      line->setFixedHeight(1);
      box->addWidget(line);
      ui::theme_gaps(rule, box, nullptr, {"space_sm", "space_xs"});
      nav_tree_->setItemWidget(rule_row, 0, rule);
    }
    own_begun = own_begun || own;
    auto* item = new QTreeWidgetItem(nav_tree_);
    item->setText(0, QString::fromStdString(d.label));
    item->setToolTip(0, QString::fromStdString(d.summary));
    item->setData(0, kRoleScreenId, QString::fromStdString(d.id));
  }
  size_desk_rule();
}

// The line's row is as tall as the line and the gap on each side of it, at any density. The
// row is looked for each time: a pointer kept to it would outlive the list it was in.
void MainWindow::size_desk_rule() {
  for (int i = 0; nav_tree_ && i < nav_tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem* row = nav_tree_->topLevelItem(i);
    const QWidget* line = nav_tree_->itemWidget(row, 0);
    if (line == nullptr || line->objectName() != QLatin1String("navDeskRule")) continue;
    const QSize size(0, 2 * ui::theme_px(nav_tree_, "space_xs") + 1);
    if (row->sizeHint(0) == size) continue;
    row->setSizeHint(0, size);
    // A new height moves the rows under the line and leaves the line's own widget as tall as it
    // was, over the desk's first screen. Laying the list out again gives the widget its row.
    nav_tree_->doItemsLayout();
  }
}

// Says which desk the sidebar shows when something other than the selector changed it: on the
// status line, and to a screen reader, which hears nothing when a list it is not on changes.
// The status line is the source because it is on show even when the sidebar is hidden.
void MainWindow::announce_nav_desk() {
  const QString said = QStringLiteral("Sidebar: %1").arg(QString::fromStdString(desk_label(nav_desk_)));
  if (footer_status_) footer_status_->setText(said);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)  // older Qt has no announcement; the status line still says it
  QAccessibleAnnouncementEvent event(footer_status_ ? static_cast<QObject*>(footer_status_) : this, said);
  QAccessible::updateAccessibility(&event);
#endif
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
