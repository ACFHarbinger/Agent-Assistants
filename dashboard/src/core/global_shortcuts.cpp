#include "core/global_shortcuts.hpp"

namespace rp::dashboard {

const std::vector<GlobalShortcutAction>& global_shortcut_actions() {
  static const std::vector<GlobalShortcutAction> kActions = {
      {"global.command_palette", "Ctrl+K", "Open the command palette"},
      {"global.settings", "Ctrl+,", "Open Application Settings"},
      {"global.shortcut_help", "F1", "Show keyboard shortcuts"},
      {"global.refresh", "F5; Ctrl+R", "Refresh the active screen"},
      {"global.focus_nav_filter", "Ctrl+L", "Focus the sidebar screen filter"},
      {"global.toggle_sidebar", "Ctrl+B", "Toggle the navigation sidebar"},
      {"global.back", "Alt+Left", "Go back in screen history"},
      {"global.forward", "Alt+Right", "Go forward in screen history"},
      {"global.previous_screen", "Ctrl+[", "Previous screen"},
      {"global.next_screen", "Ctrl+]", "Next screen"},
      {"global.font_larger", "Ctrl+=; Ctrl++", "Larger text"},
      {"global.font_smaller", "Ctrl+-", "Smaller text"},
      {"global.font_reset", "Ctrl+0", "Reset text size"},
      {"global.next_question", "Ctrl+Shift+Q", "Open the next waiting question"},
      {"global.inspector", "Ctrl+Shift+I", "Toggle the Inspector and Theme Studio drawer"},
  };
  return kActions;
}

const GlobalShortcutAction* find_global_shortcut(std::string_view id) {
  for (const auto& action : global_shortcut_actions()) {
    if (id == action.id) return &action;
  }
  return nullptr;
}

std::string shortcut_preference_key(std::string_view id) {
  return "ui.shortcuts." + std::string(id);
}

std::vector<std::string> split_shortcut_keys(std::string_view keys) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= keys.size()) {
    const size_t sep = keys.find("; ", start);
    const size_t end = sep == std::string_view::npos ? keys.size() : sep;
    std::string part(keys.substr(start, end - start));
    while (!part.empty() && part.front() == ' ') part.erase(part.begin());
    while (!part.empty() && part.back() == ' ') part.pop_back();
    if (!part.empty()) out.push_back(part);
    if (sep == std::string_view::npos) break;
    start = sep + 2;
  }
  return out;
}

std::string join_shortcut_keys(const std::vector<std::string>& keys) {
  std::string out;
  for (const auto& key : keys) {
    if (key.empty()) continue;
    if (!out.empty()) out += "; ";
    out += key;
  }
  return out;
}

bool valid_shortcut_text(std::string_view keys) {
  if (keys.empty()) return true;
  if (keys.size() > 64) return false;
  for (const char c : keys) {
    if (c < 0x20 || c > 0x7e) return false;
  }
  const auto parts = split_shortcut_keys(keys);
  return !parts.empty() && parts.size() <= 2;
}

}  // namespace rp::dashboard
