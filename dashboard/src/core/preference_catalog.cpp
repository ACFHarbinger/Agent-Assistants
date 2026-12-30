#include "core/preference_catalog.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

#include "core/global_shortcuts.hpp"
#include "core/nav_desks.hpp"
#include "core/nav_registry.hpp"
#include "core/status_bar_model.hpp"
#include "core/theme.hpp"

namespace rp::dashboard {

namespace {

std::string_view trimmed(std::string_view raw) {
  const auto first = raw.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  return raw.substr(first, raw.find_last_not_of(" \t\r\n") - first + 1);
}

std::optional<double> parse_double(std::string_view raw) {
  std::istringstream in{std::string(raw)};
  in.imbue(std::locale::classic());
  double value = 0;
  in >> std::noskipws >> value;
  if (in.fail() || in.peek() != std::char_traits<char>::eof() || !std::isfinite(value)) {
    return std::nullopt;
  }
  return value;
}

// Validators see canonical text, so these parses cannot fail for the matching type.
std::function<bool(const std::string&)> int_range(int low, int high) {
  return [low, high](const std::string& text) {
    int value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value >= low && value <= high;
  };
}

bool token(const std::string& text) { return valid_account_key(text); }

bool empty_or_account(const std::string& text) { return text.empty() || valid_account_key(text); }

// "a,b,c": account names, comma separated with no spaces. This checks the shape only: a
// url-safe token also fits the account-name rule, so callers must never pass one.
bool account_list(const std::string& text) {
  if (text.empty()) return true;
  size_t start = 0;
  while (true) {
    const size_t comma = text.find(',', start);
    const size_t end = comma == std::string::npos ? text.size() : comma;
    if (!valid_account_key(std::string_view(text).substr(start, end - start))) return false;
    if (comma == std::string::npos) return true;
    start = comma + 1;
  }
}

}  // namespace

const char* scope_name(PreferenceScope scope) {
  switch (scope) {
    case PreferenceScope::kDevice: return "device";
    case PreferenceScope::kAccount: return "account";
    case PreferenceScope::kSession: return "session";
  }
  return "device";
}

const char* type_name(PreferenceType type) {
  switch (type) {
    case PreferenceType::kString: return "text";
    case PreferenceType::kBool: return "on/off";
    case PreferenceType::kInt: return "whole number";
    case PreferenceType::kDouble: return "number";
  }
  return "text";
}

std::optional<std::string> coerce_preference(PreferenceType type, std::string_view raw) {
  if (type == PreferenceType::kString) return std::string(raw);
  const std::string_view text = trimmed(raw);
  if (type == PreferenceType::kBool) {
    std::string lower(text);
    for (char& c : lower) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (lower == "true" || lower == "1" || lower == "yes" || lower == "on") return "true";
    if (lower == "false" || lower == "0" || lower == "no" || lower == "off") return "false";
    return std::nullopt;
  }
  if (type == PreferenceType::kInt) {
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
      return std::nullopt;
    }
    return std::to_string(value);
  }
  const auto value = parse_double(text);
  if (!value) return std::nullopt;
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(15) << *value;
  return out.str();
}

std::optional<std::string> accept_preference(const PreferenceDefinition& definition,
                                             std::string_view raw) {
  auto value = coerce_preference(definition.type, raw);
  if (value && definition.validator && !definition.validator(*value)) return std::nullopt;
  return value;
}

bool valid_account_key(std::string_view key) {
  if (key.empty() || key.size() > 64) return false;
  return std::all_of(key.begin(), key.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
  });
}

const std::vector<PreferenceDefinition>& builtin_preferences() {
  using S = PreferenceScope;
  using T = PreferenceType;
  static const std::vector<PreferenceDefinition> catalog = {
      // ---- DEVICE: the window and panels on this machine's screens. --------------------------
      {"window.x", S::kDevice, T::kInt, "80", int_range(-100000, 100000), "Window left"},
      {"window.y", S::kDevice, T::kInt, "60", int_range(-100000, 100000), "Window top"},
      {"window.width", S::kDevice, T::kInt, "1360", int_range(1, 100000), "Window width"},
      {"window.height", S::kDevice, T::kInt, "860", int_range(1, 100000), "Window height"},
      {"window.maximized", S::kDevice, T::kBool, "false", {}, "Window maximized"},
      {"window.has_pos", S::kDevice, T::kBool, "false", {}, "Window position saved"},
      {"ui.sidebar_collapsed", S::kDevice, T::kBool, "false", {}, "Sidebar hidden"},
      {"ui.task_tray_collapsed", S::kDevice, T::kBool, "true", {}, "Task tray collapsed"},
      // DEVICE: only the fallback for layout.ini's last route, which is per machine; two
      // scopes for one "where was I" would let them disagree.
      {"ui.last_screen", S::kDevice, T::kString, "overview", token, "Last screen"},

      // ---- ACCOUNT: how this person reads the dashboard, and what they were working on. ------
      // Theme and text size are a person's eyesight and taste, so they follow the login.
      {"ui.theme", S::kAccount, T::kString, "velvet", token, "Theme"},
      {"ui.font_scale", S::kAccount, T::kDouble, "1", [](const std::string& text) {
         const auto value = parse_double(text);
         return value && *value >= kMinFontScale - 1e-9 && *value <= kMaxFontScale + 1e-9;
       }, "Text size"},

      // ---- DEVICE: the Server screen's launch form, needed before anyone logs in. ------------
      // No per-key validators: the screen validates the form as a whole and, if any part is
      // bad, drops all of it (auto-start included).
      {"server.host", S::kDevice, T::kString, "127.0.0.1", {}, "Server host"},
      {"server.port", S::kDevice, T::kInt, "8878", {}, "Server port"},
      {"server.cpu_job_cap", S::kDevice, T::kInt, "2", {}, "Server CPU job cap"},
      {"server.session_kind", S::kDevice, T::kString, "loopback", {}, "Server session kind"},
      {"server.auto_start", S::kDevice, T::kBool, "false", {}, "Start the server on open"},

      // ---- DEVICE: the account picker (names only, never tokens), read before login. ---------
      {"auth.profiles", S::kDevice, T::kString, "", account_list, "Known accounts"},
      {"auth.last_account", S::kDevice, T::kString, "", empty_or_account, "Last account"},

      // ---- Screens. --------------------------------------------------------------------------
      {"extract.screen_session_v1", S::kAccount, T::kString, "", {}, "Extract: last session"},
      // A folder on this machine's disks.
      {"extract.last_browse_dir", S::kDevice, T::kString, "", {}, "Extract: last folder"},
      // Which project the person is on.
      {"ca.board.workspace", S::kAccount, T::kString, "", {}, "Board: workspace"},
      {"ca.terminals.workspace", S::kAccount, T::kString, "", {}, "Terminals: workspace"},
  };
  static const std::vector<PreferenceDefinition> full = [] {
    std::vector<PreferenceDefinition> rows = catalog;
    rows.insert(rows.end(), application_preferences().begin(), application_preferences().end());
    return rows;
  }();
  return full;
}

const std::vector<PreferenceDefinition>& application_preferences() {
  using S = PreferenceScope;
  using T = PreferenceType;
  static const std::vector<PreferenceDefinition> rows = [] {
    auto one_of = [](std::vector<std::string> allowed) {
      return [allowed = std::move(allowed)](const std::string& text) {
        return std::find(allowed.begin(), allowed.end(), text) != allowed.end();
      };
    };
    auto hex = [](const std::string& text) { return text.empty() || is_valid_hex_color(text); };
    auto path = [](const std::string& text) { return is_valid_background_path(text); };
    std::vector<PreferenceDefinition> out = {
        // ---- ACCOUNT: appearance (Application Settings > Appearance and Themes). ------------
        {"ui.accent", S::kAccount, T::kString, "", hex, "Accent colour"},
        {"ui.density", S::kAccount, T::kString, "comfortable",
         one_of({"compact", "comfortable", "spacious"}), "Density"},
        {"ui.corner_radius", S::kAccount, T::kInt, "-1",
         [](const std::string& text) {
           int value = 0;
           std::from_chars(text.data(), text.data() + text.size(), value);
           return is_corner_radius_choice(value);
         },
         "Corner radius"},
        {"ui.font_family", S::kAccount, T::kString, "",
         [](const std::string& text) { return is_valid_font_family(text); }, "Font family"},
    };
    for (const auto theme : known_theme_ids()) {
      for (const auto& token : color_tokens()) {
        out.push_back({"ui.colors." + std::string(theme) + "." + token.id, S::kAccount, T::kString,
                       "", hex,
                       std::string(palette_for(theme).label) + " colour: " + token.label});
      }
    }
    std::vector<std::string> fits = {"fill", "fit", "stretch", "tile", "center"};
    out.push_back({"ui.background.enabled", S::kAccount, T::kBool, "false", {}, "Background image"});
    out.push_back({"ui.background.surface_opacity", S::kAccount, T::kInt, "100",
                   int_range(60, 100), "Background: card opacity"});
    out.push_back({"ui.background.per_theme", S::kAccount, T::kBool, "false", {},
                   "Background: one image per theme"});
    auto layer = [&](const std::string& prefix, const std::string& label) {
      out.push_back({prefix + "path", S::kAccount, T::kString, "", path, label + "image file"});
      out.push_back({prefix + "fit", S::kAccount, T::kString, "fill", one_of(fits), label + "fit"});
      out.push_back({prefix + "opacity", S::kAccount, T::kInt, "100", int_range(10, 100),
                     label + "image opacity"});
      out.push_back({prefix + "dim", S::kAccount, T::kInt, "35", int_range(0, 90), label + "dim"});
    };
    layer("ui.background.", "Background: ");
    for (const auto theme : known_theme_ids()) {
      layer("ui.background." + std::string(theme) + ".",
            "Background (" + std::string(palette_for(theme).label) + "): ");
    }

    // ---- ACCOUNT: startup and display. -------------------------------------------------------
    out.push_back({"ui.startup_screen", S::kAccount, T::kString, "",
                   [](const std::string& text) {
                     if (text.empty()) return true;
                     for (const auto& screen : default_screen_descriptors()) {
                       if (screen.id == text) return true;
                     }
                     return false;
                   },
                   "Start screen"});
    out.push_back({"ui.restore_last_screen", S::kAccount, T::kBool, "true", {},
                   "Restore the last screen"});
    // The desk the sidebar shows (core/nav_desks.hpp): how this person works, like the theme.
    out.push_back({"ui.nav_desk", S::kAccount, T::kString, kAllDesk,
                   [](const std::string& text) { return is_desk_id(text); }, "Sidebar desk"});
    out.push_back({"ui.session_restore.enabled", S::kAccount, T::kBool, "true", {},
                   "Save application state on shutdown and restore on startup"});
    out.push_back({"ui.session_restore.scope", S::kAccount, T::kString, "whole_app",
                   one_of({"current_tab", "current_category", "whole_app"}),
                   "Session state restore scope"});
    out.push_back({"ui.thumbnail_px", S::kAccount, T::kInt, "185", int_range(64, 512),
                   "Default thumbnail size"});
    out.push_back({"ui.extract_wheel_seek_ms", S::kAccount, T::kInt, "100", int_range(10, 60000),
                   "Extract video player: mouse scroll seek step"});

    // ---- ACCOUNT: the values a screen opens with when it has none saved. No search text and
    // no tier, tag, age, locked, exclude or safe-share default is offered here.
    out.push_back({"screen_defaults.tasks.status", S::kAccount, T::kString, "all",
                   one_of({"all", "pending", "in_progress", "done", "rejected"}),
                   "Tasks: status filter"});
    out.push_back({"screen_defaults.tasks.unread_only", S::kAccount, T::kBool, "false", {},
                   "Tasks: unread only"});
    out.push_back({"screen_defaults.jobs.status", S::kAccount, T::kInt, "0", int_range(0, 3),
                   "Job Queue: status filter"});
    out.push_back({"screen_defaults.media.kind", S::kAccount, T::kString, "",
                   one_of({"", "image", "video", "model"}), "Media: kind"});
    out.push_back({"screen_defaults.media.unreviewed", S::kAccount, T::kBool, "false", {},
                   "Media: unreviewed only"});
    out.push_back({"screen_defaults.library.issues_only", S::kAccount, T::kBool, "false", {},
                   "Library: issues only"});

    // ---- ACCOUNT: rebindable window shortcuts. -------------------------------------------
    for (const auto& action : global_shortcut_actions()) {
      out.push_back({shortcut_preference_key(action.id), S::kAccount, T::kString, "",
                     [](const std::string& text) { return valid_shortcut_text(text); },
                     std::string("Shortcut: ") + action.description});
    }
    for (const auto& action : screen_shortcut_actions()) {
      out.push_back({shortcut_preference_key(action.id), S::kAccount, T::kString, "",
                     [](const std::string& text) { return valid_shortcut_text(text); },
                     std::string("Shortcut: ") + action.description});
    }

    // ---- DEVICE: this machine's dashboard log, read before anyone signs in. ----------------
    out.push_back({"logging.level", S::kDevice, T::kString, "default",
                   one_of({"default", "debug", "info", "warning", "error"}), "Log level"});
    out.push_back({"logging.to_file", S::kDevice, T::kBool, "false", {}, "Write a log file"});
    return out;
  }();
  return rows;
}

}  // namespace rp::dashboard
