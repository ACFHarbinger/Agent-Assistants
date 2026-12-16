#pragma once

// The window-wide shortcuts MainWindow binds, with stable action ids so a person can rebind
// them (preference rows ui.shortcuts.<id>). Qt-free: key text is QKeySequence portable text,
// and a binding of more than one sequence joins them with "; ".

#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

struct GlobalShortcutAction {
  const char* id;           // "global.settings"
  const char* default_keys;  // "Ctrl+," or "F5; Ctrl+R"
  const char* description;
};

// Every rebindable global action, in the order MainWindow binds them.
const std::vector<GlobalShortcutAction>& global_shortcut_actions();
const GlobalShortcutAction* find_global_shortcut(std::string_view id);

// "ui.shortcuts.<id>"
std::string shortcut_preference_key(std::string_view id);

// Splits "F5; Ctrl+R" into {"F5", "Ctrl+R"}, dropping empty parts.
std::vector<std::string> split_shortcut_keys(std::string_view keys);
std::string join_shortcut_keys(const std::vector<std::string>& keys);

// Shape check for a stored binding: empty (use the default), or at most two sequences of
// printable ASCII, 64 characters in all. Qt parses the text; this only keeps junk out.
bool valid_shortcut_text(std::string_view keys);

}  // namespace rp::dashboard
