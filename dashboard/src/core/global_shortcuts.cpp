#include "core/global_shortcuts.hpp"

#include <cctype>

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

const std::vector<ScreenShortcutAction>& screen_shortcut_actions() {
  static const std::vector<ScreenShortcutAction> kActions = {
      {"review.keep", "review", "k", "Review: Keep the open item"},
      {"review.maybe", "review", "m", "Review: Maybe the open item"},
      {"review.reject", "review", "r", "Review: Reject the open item"},
  };
  return kActions;
}

const ScreenShortcutAction* find_screen_shortcut(std::string_view id) {
  for (const auto& action : screen_shortcut_actions()) {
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

std::string effective_shortcut_keys(std::string_view stored, std::string_view defaults) {
  if (stored.empty()) return std::string(defaults);
  if (stored == "none") return {};
  return std::string(stored);
}

namespace {

bool same_shortcut_token(std::string_view a, std::string_view b) {
  if (a.size() == 1 && b.size() == 1) {
    return std::tolower(static_cast<unsigned char>(a[0])) ==
           std::tolower(static_cast<unsigned char>(b[0]));
  }
  return a == b;
}

}  // namespace

bool shortcut_keys_match(std::string_view keys, std::string_view pressed) {
  if (pressed.empty()) return false;
  for (const auto& part : split_shortcut_keys(keys)) {
    if (same_shortcut_token(part, pressed)) return true;
  }
  return false;
}

std::string remap_review_key(std::string_view pressed,
                             std::string_view keep_keys,
                             std::string_view maybe_keys,
                             std::string_view reject_keys) {
  struct Row {
    std::string_view keys;
    std::string_view fallback;
  };
  const Row rows[] = {{keep_keys, "k"}, {maybe_keys, "m"}, {reject_keys, "r"}};
  bool stole_default = false;
  for (const auto& row : rows) {
    if (shortcut_keys_match(row.keys, pressed)) return std::string(row.fallback);
    if (shortcut_keys_match(row.fallback, pressed) && !shortcut_keys_match(row.keys, pressed)) {
      stole_default = true;
    }
  }
  if (stole_default) return {};
  return std::string(pressed);
}

}  // namespace rp::dashboard
