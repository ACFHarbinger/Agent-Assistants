#pragma once

// The one bridge between ThemeOptions and the preference rows that hold them (ui.theme,
// ui.font_scale, ui.accent, ui.density, ui.corner_radius, ui.font_family, ui.colors.*,
// ui.background.*). Every editor (Application Settings, the drawer studio, the sidebar combo,
// the text-size keys) reads and writes appearance through these, so there is one source.
// Qt-free.

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/settings_store.hpp"
#include "core/theme.hpp"

namespace rp::dashboard {

// Effective value of a preference key as canonical text.
using PreferenceLookup = std::function<std::string(const std::string& key)>;

std::string color_preference_key(std::string_view theme_id, std::string_view token);
// "ui.background.<field>" when theme_id is empty, else "ui.background.<theme>.<field>".
std::string background_preference_key(std::string_view theme_id, std::string_view field);

// Every appearance key, in catalog order.
const std::vector<std::string>& appearance_keys();
bool is_appearance_key(std::string_view key);

ThemeOptions theme_options_from(const PreferenceLookup& value_of);
ThemeOptions load_theme_options(const SettingsStore& store);

// The canonical text of every appearance key for `options`.
std::map<std::string, std::string> theme_option_values(const ThemeOptions& options);

// Writes what differs from the store; a value equal to its default is reset (left unset).
// Returns true when a key changed. Does not save.
bool store_theme_options(SettingsStore& store, const ThemeOptions& options);

}  // namespace rp::dashboard
