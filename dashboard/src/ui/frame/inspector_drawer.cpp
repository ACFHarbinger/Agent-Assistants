// Collapsible Docked Right Inspector Drawer (Option B / Hybrid chrome).
#include "ui/frame/inspector_drawer.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::ui {

InspectorDrawer::InspectorDrawer(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("inspectorDrawer"));
  setProperty("card", true);
  setFrameShape(QFrame::StyledPanel);
  setMinimumWidth(kMinWidth);
  setMaximumWidth(kMaxWidth);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  setAccessibleName(QStringLiteral("Inspector drawer"));

  auto* root = new QVBoxLayout(this);
  theme_gaps(this, root, "space_md", {"space_lg", "space_md", "space_lg", "space_lg"});

  // Compact header: title + collapse button.
  auto* header_row = new QHBoxLayout();
  theme_gaps(this, header_row, "space_sm", {"0"});

  title_label_ = new QLabel(QStringLiteral("Inspector"), this);
  title_label_->setObjectName(QStringLiteral("inspectorDrawerTitle"));
  header_row->addWidget(title_label_, /*stretch*/ 1);

  close_btn_ = new QPushButton(QStringLiteral("\u00d7"), this);
  close_btn_->setObjectName(QStringLiteral("inspectorDrawerClose"));
  close_btn_->setProperty("role", QStringLiteral("ghost"));
  close_btn_->setToolTip(QStringLiteral("Collapse inspector drawer"));
  close_btn_->setAccessibleName(QStringLiteral("Collapse inspector drawer"));
  close_btn_->setFixedSize(24, 24);
  connect(close_btn_, &QPushButton::clicked, this, [this] { set_expanded(false); });
  header_row->addWidget(close_btn_);

  root->addLayout(header_row);

  // Four named tab slots: Tasks | Timeline | Inspector | Theme.
  tabs_ = new QTabWidget(this);
  tabs_->setObjectName(QStringLiteral("inspectorDrawerTabs"));
  tabs_->setDocumentMode(true);

  constexpr std::array<DrawerTab, kTabCount> kOrder = {
      DrawerTab::Tasks,
      DrawerTab::Timeline,
      DrawerTab::Inspector,
      DrawerTab::Theme,
  };

  for (const DrawerTab tab : kOrder) {
    const int idx = tab_index(tab);
    auto* host = new QWidget(tabs_);
    host->setObjectName(QStringLiteral("inspectorDrawerSlot_%1").arg(idx));
    auto* slot_layout = new QVBoxLayout(host);
    theme_gaps(host, slot_layout, "0", {"0", "space_xs", "0", "0"});

    auto* placeholder = new QLabel(tab_placeholder_text(tab), host);
    placeholder->setObjectName(QStringLiteral("mutedLabel"));
    placeholder->setWordWrap(true);
    placeholder->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    slot_layout->addWidget(placeholder);

    slots_[static_cast<std::size_t>(idx)] = TabSlot{host, slot_layout, placeholder, nullptr};
    tabs_->addTab(host, tab_label(tab));
  }

  connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
    if (index >= 0 && index < kTabCount) {
      emit active_tab_changed(static_cast<DrawerTab>(index));
    }
  });

  root->addWidget(tabs_, /*stretch*/ 1);

  // Default collapsed so small viewports are never crowded.
  expanded_ = false;
  setVisible(false);
}

void InspectorDrawer::set_expanded(bool expanded) {
  if (expanded_ == expanded) return;
  expanded_ = expanded;
  setVisible(expanded_);
  updateGeometry();
  emit expanded_changed(expanded_);
}

void InspectorDrawer::open_tab(DrawerTab tab) {
  set_active_tab(tab);
  set_expanded(true);
}

InspectorDrawer::DrawerTab InspectorDrawer::active_tab() const {
  const int idx = tabs_ ? tabs_->currentIndex() : 0;
  if (idx < 0 || idx >= kTabCount) return DrawerTab::Tasks;
  return static_cast<DrawerTab>(idx);
}

void InspectorDrawer::set_active_tab(DrawerTab tab) {
  const int idx = tab_index(tab);
  if (tabs_ && idx >= 0 && idx < kTabCount) {
    tabs_->setCurrentIndex(idx);
  }
}

void InspectorDrawer::set_tab_widget(DrawerTab tab, QWidget* widget) {
  const int idx = tab_index(tab);
  if (idx < 0 || idx >= kTabCount) return;

  TabSlot& slot = slots_[static_cast<std::size_t>(idx)];
  if (slot.injected == widget) return;

  if (slot.injected != nullptr) {
    slot.layout->removeWidget(slot.injected);
    slot.injected->hide();
    slot.injected->deleteLater();
    slot.injected = nullptr;
  }

  if (widget != nullptr) {
    widget->setParent(slot.host);
    slot.placeholder->setVisible(false);
    slot.layout->addWidget(widget, /*stretch*/ 1);
    widget->setVisible(true);
    slot.injected = widget;
  } else {
    slot.placeholder->setVisible(true);
  }
}

QWidget* InspectorDrawer::tab_widget(DrawerTab tab) const {
  const int idx = tab_index(tab);
  if (idx < 0 || idx >= kTabCount) return nullptr;
  return slots_[static_cast<std::size_t>(idx)].injected;
}

void InspectorDrawer::set_title(const QString& title) {
  if (title_label_) {
    title_label_->setText(title);
  }
}

QString InspectorDrawer::title() const {
  return title_label_ ? title_label_->text() : QString();
}

void InspectorDrawer::set_drawer_width(int width) {
  preferred_width_ = std::clamp(width, kMinWidth, kMaxWidth);
  updateGeometry();
}

QSize InspectorDrawer::sizeHint() const {
  return QSize(preferred_width_, 600);
}

int InspectorDrawer::tab_index(DrawerTab tab) {
  return static_cast<int>(tab);
}

QString InspectorDrawer::tab_label(DrawerTab tab) {
  switch (tab) {
    case DrawerTab::Tasks:
      return QStringLiteral("Tasks");
    case DrawerTab::Timeline:
      return QStringLiteral("Timeline");
    case DrawerTab::Inspector:
      return QStringLiteral("Inspector");
    case DrawerTab::Theme:
      return QStringLiteral("Theme");
  }
  return QStringLiteral("Inspector");
}

QString InspectorDrawer::tab_placeholder_text(DrawerTab tab) {
  switch (tab) {
    case DrawerTab::Tasks:
      return QStringLiteral("No open tasks panel docked.");
    case DrawerTab::Timeline:
      return QStringLiteral("Select an event or agent to inspect its timeline.");
    case DrawerTab::Inspector:
      return QStringLiteral("Select a node or item to inspect details.");
    case DrawerTab::Theme:
      return QStringLiteral("Theme Studio not attached.");
  }
  return QString();
}

}  // namespace rp::dashboard::ui
