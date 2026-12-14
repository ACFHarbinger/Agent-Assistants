#pragma once

// Collapsible Docked Right Inspector Drawer (Option B / Hybrid chrome).
// Docks cleanly beside the central screen without ever covering headers or
// tables, and exposes four named tab slots (Tasks, Timeline, Inspector, Theme)
// that accept injected QWidget instances so MainWindow can dock views without
// circular header dependencies.

#include <QFrame>
#include <QString>

#include <array>

class QLabel;
class QPushButton;
class QTabWidget;
class QVBoxLayout;
class QWidget;

namespace rp::dashboard::ui {

class InspectorDrawer : public QFrame {
  Q_OBJECT

 public:
  enum class DrawerTab : int {
    Tasks = 0,
    Timeline = 1,
    Inspector = 2,
    Theme = 3,
  };
  Q_ENUM(DrawerTab)

  static constexpr int kTabCount = 4;
  static constexpr int kDefaultWidth = 340;
  static constexpr int kMinWidth = 260;
  static constexpr int kMaxWidth = 520;

  explicit InspectorDrawer(QWidget* parent = nullptr);

  bool is_expanded() const { return expanded_; }
  void set_expanded(bool expanded);
  void toggle_expanded() { set_expanded(!expanded_); }

  // Selects `tab` and expands the drawer if currently collapsed.
  void open_tab(DrawerTab tab);

  DrawerTab active_tab() const;
  void set_active_tab(DrawerTab tab);

  // Injects (or replaces) the widget displayed in `tab`. Passing nullptr
  // removes any previously injected widget and restores the default placeholder.
  // The drawer takes parent ownership of the installed widget.
  void set_tab_widget(DrawerTab tab, QWidget* widget);
  QWidget* tab_widget(DrawerTab tab) const;

  void set_title(const QString& title);
  QString title() const;

  void set_drawer_width(int width);

  // Inspection / integration accessors.
  QTabWidget* tabs() const { return tabs_; }
  QPushButton* close_button() const { return close_btn_; }
  QLabel* title_label() const { return title_label_; }

  QSize sizeHint() const override;

 signals:
  void expanded_changed(bool expanded);
  void active_tab_changed(DrawerTab tab);

 private:
  struct TabSlot {
    QWidget* host = nullptr;
    QVBoxLayout* layout = nullptr;
    QLabel* placeholder = nullptr;
    QWidget* injected = nullptr;
  };

  static int tab_index(DrawerTab tab);
  static QString tab_label(DrawerTab tab);
  static QString tab_placeholder_text(DrawerTab tab);

  bool expanded_ = false;
  int preferred_width_ = kDefaultWidth;
  QLabel* title_label_ = nullptr;
  QPushButton* close_btn_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  std::array<TabSlot, kTabCount> slots_{};
};

}  // namespace rp::dashboard::ui
