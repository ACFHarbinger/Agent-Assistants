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

struct ScreenShortcutAction {
  const char* id;            // "review.keep"
  const char* screen_id;     // "review"
  const char* default_keys;  // "k"
  const char* description;
};

// Every rebindable global action, in the order MainWindow binds them.
const std::vector<GlobalShortcutAction>& global_shortcut_actions();
const GlobalShortcutAction* find_global_shortcut(std::string_view id);

// Rebindable keys that belong to one screen. Same preference shape as the globals.
const std::vector<ScreenShortcutAction>& screen_shortcut_actions();
const ScreenShortcutAction* find_screen_shortcut(std::string_view id);

// "ui.shortcuts.<id>"
std::string shortcut_preference_key(std::string_view id);

// Splits "F5; Ctrl+R" into {"F5", "Ctrl+R"}, dropping empty parts.
std::vector<std::string> split_shortcut_keys(std::string_view keys);
std::string join_shortcut_keys(const std::vector<std::string>& keys);

// Shape check for a stored binding: empty (use the default), or at most two sequences of
// printable ASCII, 64 characters in all. Qt parses the text; this only keeps junk out.
bool valid_shortcut_text(std::string_view keys);

// Empty stored text uses `defaults`; "none" unbinds.
std::string effective_shortcut_keys(std::string_view stored, std::string_view defaults);

// True when `pressed` is one sequence in `keys`. A single letter matches either case.
bool shortcut_keys_match(std::string_view keys, std::string_view pressed);

// Maps a pressed Review key through the current screen-local bindings. Returns the
// default key `review_action_for_key` understands, empty when a default was rebound
// away, or `pressed` unchanged when no Review action owns it.
std::string remap_review_key(std::string_view pressed,
                             std::string_view keep_keys,
                             std::string_view maybe_keys,
                             std::string_view reject_keys);

}  // namespace rp::dashboard
