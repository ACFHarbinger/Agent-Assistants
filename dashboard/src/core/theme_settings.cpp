#include "core/theme_settings.hpp"

#include <charconv>

namespace rp::dashboard {

namespace {

constexpr const char* kLayerFields[] = {"path", "fit", "opacity", "dim"};

int to_int(const std::string& text, int fallback) {
  int value = fallback;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  return result.ec == std::errc{} ? value : fallback;
}

BackgroundLayer layer_from(const PreferenceLookup& value_of, std::string_view theme_id) {
  BackgroundLayer layer;
  layer.path = value_of(background_preference_key(theme_id, "path"));
  layer.fit = parse_background_fit(value_of(background_preference_key(theme_id, "fit")));
  layer.opacity = to_int(value_of(background_preference_key(theme_id, "opacity")), 100);
  layer.dim = to_int(value_of(background_preference_key(theme_id, "dim")), 35);
  return layer;
}

void put_layer(std::map<std::string, std::string>& out, std::string_view theme_id,
               const BackgroundLayer& layer) {
  out[background_preference_key(theme_id, "path")] = layer.path;
  out[background_preference_key(theme_id, "fit")] = background_fit_id(layer.fit);
  out[background_preference_key(theme_id, "opacity")] = std::to_string(layer.opacity);
  out[background_preference_key(theme_id, "dim")] = std::to_string(layer.dim);
}

}  // namespace

std::string color_preference_key(std::string_view theme_id, std::string_view token) {
  return "ui.colors." + std::string(theme_id) + "." + std::string(token);
}

std::string background_preference_key(std::string_view theme_id, std::string_view field) {
  if (theme_id.empty()) return "ui.background." + std::string(field);
  return "ui.background." + std::string(theme_id) + "." + std::string(field);
}

const std::vector<std::string>& appearance_keys() {
  static const std::vector<std::string> kKeys = [] {
    std::vector<std::string> keys = {"ui.theme",       "ui.font_scale",    "ui.accent",
                                     "ui.density",     "ui.corner_radius", "ui.font_family"};
    for (const auto theme : known_theme_ids()) {
      for (const auto& token : color_tokens()) keys.push_back(color_preference_key(theme, token.id));
    }
    for (const char* field : {"enabled", "surface_opacity", "per_theme"}) {
      keys.push_back(background_preference_key("", field));
    }
    for (const char* field : kLayerFields) keys.push_back(background_preference_key("", field));
    for (const auto theme : known_theme_ids()) {
      for (const char* field : kLayerFields) keys.push_back(background_preference_key(theme, field));
    }
    return keys;
  }();
  return kKeys;
}

bool is_appearance_key(std::string_view key) {
  for (const auto& known : appearance_keys()) {
    if (known == key) return true;
  }
  return false;
}

ThemeOptions theme_options_from(const PreferenceLookup& value_of) {
  ThemeOptions options;
  options.theme_id = normalize_theme_id(value_of("ui.theme"));
  const auto scale = coerce_preference(PreferenceType::kDouble, value_of("ui.font_scale"));
  options.font_scale = 1.0;
  if (scale) std::from_chars(scale->data(), scale->data() + scale->size(), options.font_scale);
  options.accent_override = value_of("ui.accent");
  options.density = parse_density(value_of("ui.density"));
  options.corner_radius = to_int(value_of("ui.corner_radius"), -1);
  options.font_family = value_of("ui.font_family");
  for (const auto theme : known_theme_ids()) {
    for (const auto& token : color_tokens()) {
      const std::string hex = value_of(color_preference_key(theme, token.id));
      if (!hex.empty()) options.colors[std::string(theme)][token.id] = hex;
    }
  }
  options.background.enabled = value_of(background_preference_key("", "enabled")) == "true";
  options.background.surface_opacity =
      to_int(value_of(background_preference_key("", "surface_opacity")), 100);
  options.background.per_theme = value_of(background_preference_key("", "per_theme")) == "true";
  options.background.global = layer_from(value_of, "");
  for (const auto theme : known_theme_ids()) {
    options.background.by_theme[std::string(theme)] = layer_from(value_of, theme);
  }
  return normalize_theme_options(options);
}

ThemeOptions load_theme_options(const SettingsStore& store) {
  return theme_options_from([&store](const std::string& key) { return store.value(key); });
}

std::map<std::string, std::string> theme_option_values(const ThemeOptions& raw) {
  const ThemeOptions options = normalize_theme_options(raw);
  std::map<std::string, std::string> out;
  out["ui.theme"] = options.theme_id;
  char scale[32];
  const auto written = std::to_chars(scale, scale + sizeof(scale), options.font_scale);
  out["ui.font_scale"] =
      coerce_preference(PreferenceType::kDouble, std::string(scale, written.ptr)).value_or("1");
  out["ui.accent"] = options.accent_override;
  out["ui.density"] = density_id(options.density);
  out["ui.corner_radius"] = std::to_string(options.corner_radius);
  out["ui.font_family"] = options.font_family;
  for (const auto theme : known_theme_ids()) {
    const auto set = options.colors.find(std::string(theme));
    for (const auto& token : color_tokens()) {
      std::string hex;
      if (set != options.colors.end()) {
        if (const auto it = set->second.find(token.id); it != set->second.end()) hex = it->second;
      }
      out[color_preference_key(theme, token.id)] = hex;
    }
  }
  out[background_preference_key("", "enabled")] = options.background.enabled ? "true" : "false";
  out[background_preference_key("", "surface_opacity")] =
      std::to_string(options.background.surface_opacity);
  out[background_preference_key("", "per_theme")] = options.background.per_theme ? "true" : "false";
  put_layer(out, "", options.background.global);
  for (const auto theme : known_theme_ids()) {
    const auto it = options.background.by_theme.find(std::string(theme));
    put_layer(out, theme, it == options.background.by_theme.end() ? BackgroundLayer{} : it->second);
  }
  return out;
}

bool store_theme_options(SettingsStore& store, const ThemeOptions& options) {
  bool changed = false;
  for (const auto& [key, value] : theme_option_values(options)) {
    const PreferenceDefinition* definition = store.definition(key);
    if (!definition) continue;
    if (value == definition->default_value) {
      if (store.contains(key)) {
        store.reset_to_default(key);
        changed = true;
      }
    } else if (store.value(key) != value) {
      changed |= store.set_value(key, value);
    }
  }
  return changed;
}

}  // namespace rp::dashboard
