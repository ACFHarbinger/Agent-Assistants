#include "app/main_window.hpp"
#include "core/global_shortcuts.hpp"
#include "core/nav_desks.hpp"

#include <QPointer>

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "screens/curate/curate_screen.hpp"
#include "screens/research/research_runs_panel.hpp"
#include "screens/research/research_screen.hpp"
#include "ui/frame/layout_store.hpp"

namespace {

constexpr const char* kPaletteUsageKey = "layout/palette_usage";

rp::dashboard::PaletteUsage load_palette_usage() {
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  return rp::dashboard::parse_palette_usage(
      settings->value(QString::fromLatin1(kPaletteUsageKey)).toString().toStdString());
}

void save_palette_usage(const rp::dashboard::PaletteUsage& usage) {
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  settings->setValue(QString::fromLatin1(kPaletteUsageKey),
                     QString::fromStdString(rp::dashboard::format_palette_usage(usage)));
  settings->sync();
}

bool palette_param_missing(const std::map<std::string, std::string>& params, const char* key) {
  const auto it = params.find(key);
  return it == params.end() || it->second.empty();
}

}  // namespace

namespace rp::dashboard {

void MainWindow::focus_nav_filter() {
  if (!nav_filter_) return;
  if (sidebar_collapsed_) {
    set_sidebar_collapsed(false);
  }
  nav_filter_->setFocus(Qt::ShortcutFocusReason);
  nav_filter_->selectAll();
}

void MainWindow::refresh_active_screen() {
  if (active_screen_id_.empty()) return;
  auto it = screens_.find(active_screen_id_);
  if (it == screens_.end() || !it->second) return;
  const std::string label = it->second->descriptor().label;
  const NavigationRequest req = (active_route_.screen_id == active_screen_id_)
                                    ? active_route_
                                    : NavigationRequest{active_screen_id_, {}};
  it->second->on_activated(req);
  if (footer_status_) {
    footer_status_->setText(
        QString("Refreshed %1").arg(QString::fromStdString(label.empty() ? active_screen_id_ : label)));
  }
}

std::vector<PaletteEntry> MainWindow::collect_palette_entries(
    std::vector<std::function<void()>>* action_callbacks) const {
  auto* self = const_cast<MainWindow*>(this);
  std::vector<PaletteEntry> entries;
  if (action_callbacks) action_callbacks->clear();

  auto push_action = [&](std::string id,
                         std::string label,
                         std::string category,
                         std::string shortcut,
                         std::string keywords,
                         PaletteKind kind,
                         std::function<void()> fn) {
    PaletteEntry e;
    e.id = std::move(id);
    e.label = std::move(label);
    e.category = std::move(category);
    e.shortcut = std::move(shortcut);
    e.keywords = std::move(keywords);
    e.kind = kind;
    if (action_callbacks) {
      e.action_index = action_callbacks->size();
      action_callbacks->push_back(std::move(fn));
    }
    entries.push_back(std::move(e));
  };

  // 1. Active screen commands registered dynamically via rp::dashboard::Screen::commands().
  std::string active_label = "Current Screen";
  bool screen_provides_refresh = false;
  if (!active_screen_id_.empty()) {
    const ScreenDescriptor active_desc = descriptor_for_id(active_screen_id_);
    if (!active_desc.label.empty()) active_label = active_desc.label;
    if (auto it = screens_.find(active_screen_id_); it != screens_.end() && it->second) {
      for (auto& cmd : it->second->commands()) {
        if (cmd.label.empty() || !cmd.invoke) continue;
        if (cmd.shortcut == "F5" || cmd.shortcut == "F5 / Ctrl+R") {
          screen_provides_refresh = true;
        }
        std::string cat = cmd.category.empty() ? active_label : cmd.category;
        std::string cid = cmd.id.empty() ? (active_screen_id_ + "." + cmd.label) : cmd.id;
        push_action(std::move(cid), std::move(cmd.label), std::move(cat), std::move(cmd.shortcut),
                    std::move(cmd.keywords), PaletteKind::ScreenAction, std::move(cmd.invoke));
      }
    }
  }

  // 2. Global dashboard actions.
  if (!screen_provides_refresh) {
    push_action("global.refresh", "Refresh " + active_label, "Global", "F5",
                "reload refresh sync active screen", PaletteKind::GlobalAction,
                [self]() { self->refresh_active_screen(); });
  }
  if (settings_) {
    push_action("global.settings", "Application Settings", "Global", "Ctrl+,",
                "preferences account appearance layout theme", PaletteKind::GlobalAction,
                [self]() { self->open_application_settings(); });
  }
  push_action("global.shortcuts", "Show Keyboard Shortcuts", "Global", "F1",
              "help keys bindings hotkeys shortcuts overlay", PaletteKind::GlobalAction,
              [self]() { self->open_shortcut_help(); });
  push_action("global.health", "Check Control Server Health", "Global", "",
              "control server status ping reconnect online offline", PaletteKind::GlobalAction,
              [self]() { self->check_control_health(); });
  push_action("global.nav_filter", "Focus Sidebar Screen Filter", "Global", "Ctrl+L",
              "sidebar search filter navigation screens", PaletteKind::GlobalAction,
              [self]() { self->focus_nav_filter(); });
  push_action("global.sidebar.toggle", "Toggle Navigation Sidebar", "Global", "Ctrl+B",
              "sidebar collapse expand hide show navigation", PaletteKind::GlobalAction,
              [self]() { self->toggle_sidebar(); });
  for (const std::string& desk : desk_choices()) {
    const std::string label = desk_label(desk);
    push_action("global.desk." + desk, (desk == kAllDesk ? "Sidebar: Show " : "Sidebar: Open ") + label, "Global",
                "", "desk sidebar screens group workspace filter " + label, PaletteKind::GlobalAction,
                [self, desk]() {
                  self->set_nav_desk(desk);
                  self->announce_nav_desk();  // the sidebar may be hidden, or the keyboard elsewhere
                });
  }
  push_action("global.nav.back", "Navigate Back", "Global", "Alt+Left",
              "back history previous route navigation", PaletteKind::GlobalAction,
              [self]() { self->navigate_back(); });
  push_action("global.nav.forward", "Navigate Forward", "Global", "Alt+Right",
              "forward history next route navigation", PaletteKind::GlobalAction,
              [self]() { self->navigate_forward(); });
  push_action("global.screen.prev", "Previous Screen", "Global", "Ctrl+[",
              "previous screen cycle navigation", PaletteKind::GlobalAction,
              [self]() { self->cycle_screen(-1); });
  push_action("global.screen.next", "Next Screen", "Global", "Ctrl+]",
              "next screen cycle navigation", PaletteKind::GlobalAction,
              [self]() { self->cycle_screen(1); });
  push_action("global.tray.collapse", "Collapse Task Tray", "Global", "Esc",
              "tasks tray hide overlay escape", PaletteKind::GlobalAction, [self]() {
                if (self->task_tray_ && self->task_tray_->panel_shown()) {
                  self->task_tray_->set_collapsed(true);
                }
              });
  push_action("global.reset_layout", "Reset Window Layout & Screen Filters", "Global", "",
              "reset clear layout window geometry state splitters filters sort default",
              PaletteKind::GlobalAction, [self]() { self->reset_layout(); });
  push_action("global.theme.velvet", "Switch Theme: Velvet", "Global", "",
              "theme appearance dark velvet warm", PaletteKind::GlobalAction,
              [self]() { self->apply_theme("velvet"); });
  push_action("global.theme.obsidian", "Switch Theme: Obsidian", "Global", "",
              "theme appearance dark obsidian violet", PaletteKind::GlobalAction,
              [self]() { self->apply_theme("obsidian"); });
  push_action("global.theme.parchment", "Switch Theme: Parchment", "Global", "",
              "theme appearance light parchment paper", PaletteKind::GlobalAction,
              [self]() { self->apply_theme("parchment"); });
  push_action("global.font_up", "Increase Font Size", "Accessibility", "Ctrl+=",
              "font scale zoom larger accessibility text", PaletteKind::GlobalAction,
              [self]() { self->step_font_scale_by(1); });
  push_action("global.font_down", "Decrease Font Size", "Accessibility", "Ctrl+-",
              "font scale zoom smaller accessibility text", PaletteKind::GlobalAction,
              [self]() { self->step_font_scale_by(-1); });
  push_action("global.font_reset", "Reset Font Size (100%)", "Accessibility", "Ctrl+0",
              "font scale reset default 100 accessibility text", PaletteKind::GlobalAction,
              [self]() { self->set_font_scale(1.0); });
  push_action("global.dismiss_toast", "Dismiss Notification Toast", "Global", "Esc",
              "toast notification dismiss clear hide", PaletteKind::GlobalAction,
              [self]() { self->dismiss_notification(); });

  // 3–4. Route params for jumps: the open route, then a live Research run or
  // Curate set that is selected on screen but not yet written to the route.
  const NavigationRequest route = (active_route_.screen_id == active_screen_id_)
                                      ? active_route_
                                      : NavigationRequest{active_screen_id_, {}};
  std::map<std::string, std::string> jump_params = route.params;
  if (active_screen_id_ == "research" && palette_param_missing(jump_params, "run")) {
    if (auto it = screens_.find("research"); it != screens_.end() && it->second) {
      if (auto* widget = qobject_cast<research::ResearchWidget*>(it->second->widget())) {
        if (widget->runs()) {
          const std::string run = widget->runs()->selected_run().toStdString();
          if (!run.empty()) jump_params["run"] = run;
        }
      }
    }
  }
  if (active_screen_id_ == "curate" && palette_param_missing(jump_params, "set")) {
    if (auto it = screens_.find("curate"); it != screens_.end() && it->second) {
      if (auto* widget = qobject_cast<curate::CurateWidget*>(it->second->widget())) {
        if (widget->current_set() && !widget->current_set()->id.empty()) {
          jump_params["set"] = widget->current_set()->id;
        }
      }
    }
  }

  std::map<std::string, std::string> screen_labels;
  for (const auto& id : screen_order_) {
    const ScreenDescriptor d = descriptor_for_id(id);
    if (!d.id.empty() && !d.label.empty()) screen_labels[d.id] = d.label;
  }

  // Jump commands for all registered screens without eagerly materializing lazy widgets.
  for (const auto& id : screen_order_) {
    const ScreenDescriptor d = descriptor_for_id(id);
    if (d.id.empty()) continue;
    PaletteEntry e;
    e.id = "screen." + d.id;
    e.label = "Go to " + d.label;
    e.category = d.group.empty() ? "Screens" : d.group;
    e.keywords = d.id + " " + d.label + " " + d.summary;
    e.kind = PaletteKind::ScreenJump;
    e.screen_id = d.id;
    palette_carry_route_params(e, jump_params);
    entries.push_back(std::move(e));
  }

  // Destinations that depend on the open screen and its route.
  auto context = palette_context_destinations(active_screen_id_, jump_params, screen_labels);
  entries.insert(entries.end(), context.begin(), context.end());

  return entries;
}

std::vector<ShortcutGroup> MainWindow::collect_shortcut_groups() const {
  std::string active_label = "Dashboard";
  std::vector<ShortcutHint> screen_shortcuts;
  if (!active_screen_id_.empty()) {
    const ScreenDescriptor active_desc = descriptor_for_id(active_screen_id_);
    if (!active_desc.label.empty()) active_label = active_desc.label;
    if (auto it = screens_.find(active_screen_id_); it != screens_.end() && it->second) {
      screen_shortcuts = it->second->shortcuts();
    }
  }
  // A rebound global shortcut shows its own keys; the stock list otherwise.
  bool rebound = false;
  for (const auto& action : global_shortcut_actions()) {
    rebound |= settings_ && settings_->contains(shortcut_preference_key(action.id));
  }
  if (!rebound) return build_shortcut_groups(active_label, screen_shortcuts, default_global_shortcuts());
  std::vector<ShortcutHint> globals;
  for (const auto& action : global_shortcut_actions()) {
    QStringList keys;
    for (const QKeySequence& key : shortcut_keys(action.id)) {
      keys << key.toString(QKeySequence::PortableText);
    }
    globals.push_back({keys.join(QStringLiteral(" / ")).toStdString(), action.description, "Global"});
  }
  globals.push_back({"Esc", "Clear nav filter, dismiss toast, collapse task tray, or close dialog",
                     "Global"});
  return build_shortcut_groups(active_label, screen_shortcuts, globals);
}

CommandPaletteDialog* MainWindow::open_command_palette() {
  if (shortcut_help_dialog_) {
    shortcut_help_dialog_->close();
  }
  if (palette_dialog_) {
    palette_dialog_->show();
    palette_dialog_->raise();
    palette_dialog_->activateWindow();
    return palette_dialog_.data();
  }

  auto callbacks = std::make_shared<std::vector<std::function<void()>>>();
  std::vector<PaletteEntry> entries = collect_palette_entries(callbacks.get());

  auto* dlg = new CommandPaletteDialog(
      std::move(entries),
      [this, callbacks](const PaletteEntry& chosen) {
        if (palette_dialog_) save_palette_usage(palette_dialog_->usage());
        if (chosen.kind == PaletteKind::ScreenJump || chosen.kind == PaletteKind::Entity) {
          if (!chosen.screen_id.empty()) {
            const std::string desk_before = nav_desk_;
            NavigationRequest req{chosen.screen_id, chosen.params};
            if (chosen.kind == PaletteKind::Entity && !chosen.target.empty()) {
              if (chosen.screen_id == "research") req.params["run"] = chosen.target;
              else if (chosen.screen_id == "curate") req.params["set"] = chosen.target;
              else if (chosen.screen_id == "tasks") req.params["open"] = chosen.target;
            }
            if (navigate_to(req) && footer_status_) {
              if (chosen.kind == PaletteKind::Entity) {
                footer_status_->setText(
                    QString("Opened %1").arg(QString::fromStdString(chosen.label)));
              } else {
                // The entry reads "Go to Blind"; the line names the screen it went to.
                const std::string screen = descriptor_for_id(active_screen_id_).label;
                const std::string& name = screen.empty() ? chosen.label : screen;
                QString said = QString("Jumped to %1").arg(QString::fromStdString(name));
                if (nav_desk_ != desk_before) {
                  said += QStringLiteral(" · sidebar: %1").arg(QString::fromStdString(desk_label(nav_desk_)));
                }
                footer_status_->setText(said);
              }
            }
          }
          return;
        }
        if (chosen.action_index < callbacks->size() && (*callbacks)[chosen.action_index]) {
          (*callbacks)[chosen.action_index]();
        }
      },
      this);
  dlg->setWindowModality(Qt::WindowModal);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  dlg->set_usage(load_palette_usage());
  palette_dialog_ = dlg;
  dlg->show();
  dlg->raise();
  dlg->activateWindow();
  if (api_) {
    QPointer<CommandPaletteDialog> live = dlg;
    api_->get_json(QStringLiteral("/research/runs"), dlg, [live](const ApiResponse& resp) {
      if (!live || !resp.ok) return;
      live->append_entries(palette_run_entries(resp.raw_body.toStdString()));
    });
    api_->get_json(QStringLiteral("/sets"), dlg, [live](const ApiResponse& resp) {
      if (!live || !resp.ok) return;
      live->append_entries(palette_set_entries(resp.raw_body.toStdString()));
    });
    api_->get_json(QStringLiteral("/tasks"), dlg, [live](const ApiResponse& resp) {
      if (!live || !resp.ok) return;
      live->append_entries(palette_task_entries(resp.raw_body.toStdString()));
    });
  }
  return dlg;
}

ShortcutHelpDialog* MainWindow::open_shortcut_help() {
  if (palette_dialog_) {
    palette_dialog_->close();
  }
  if (shortcut_help_dialog_) {
    shortcut_help_dialog_->show();
    shortcut_help_dialog_->raise();
    shortcut_help_dialog_->activateWindow();
    return shortcut_help_dialog_.data();
  }

  std::string active_label = "Dashboard";
  if (!active_screen_id_.empty()) {
    const ScreenDescriptor active_desc = descriptor_for_id(active_screen_id_);
    if (!active_desc.label.empty()) active_label = active_desc.label;
  }

  auto* dlg = new ShortcutHelpDialog(active_label, collect_shortcut_groups(), this);
  dlg->setWindowModality(Qt::WindowModal);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  shortcut_help_dialog_ = dlg;
  dlg->show();
  dlg->raise();
  dlg->activateWindow();
  return dlg;
}


}  // namespace rp::dashboard
