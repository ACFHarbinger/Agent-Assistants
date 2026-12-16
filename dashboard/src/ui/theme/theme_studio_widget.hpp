#pragma once

// Standalone Theme Studio widget (UI-UPGRADE Phase 2/3).
// Provides base theme selection (Obsidian / Velvet / Parchment), 6 accent
// colour presets + custom hex input + Reset, UI density segmented buttons
// (Compact / Comfortable / Spacious), a live font-scale slider [0.85, 1.50],
// and an embedded Live Preview Sandbox card.
//
// Emits `theme_changed(ThemeOptions)` on every live change; MainWindow applies it and stores
// it in the account's preference rows (ui.theme, ui.accent, ui.density, ui.font_scale), the
// same rows Application Settings edits. With an options source set (MainWindow sets one),
// Reload reads from it. Without one the widget keeps its old standalone behaviour and
// persists to QSettings (IniFormat via LayoutStore / optional explicit INI path) under
// `ui/theme`, `ui/accent`, `ui/density`, and `ui/font_scale`.

#include <QMetaType>
#include <QString>
#include <QWidget>

#include <functional>
#include <string>
#include <vector>

#include "core/theme.hpp"

class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

namespace rp::dashboard::ui {

class ThemeStudioWidget : public QWidget {
  Q_OBJECT

 public:
  // If `settings_ini_path` is empty, uses LayoutStore::make_settings() so
  // QSettings::IniFormat and IsolatedSettings test sandboxes are honored.
  explicit ThemeStudioWidget(QWidget* parent = nullptr,
                             const QString& settings_ini_path = QString());

  rp::dashboard::ThemeOptions current_options() const { return options_; }

  void set_options(const rp::dashboard::ThemeOptions& options,
                   bool persist = false,
                   bool emit_signal = false);
  void reload_from_settings();
  // Resets what this panel shows (theme, accent, density, text size) and keeps the rest.
  void reset_to_defaults();
  void apply_and_save();
  // Where Reload reads the saved options; while set, the widget never writes layout.ini.
  void set_options_source(std::function<rp::dashboard::ThemeOptions()> source);

  // Static persistence helpers for MainWindow startup & tests.
  static rp::dashboard::ThemeOptions load_saved_options(
      const QString& settings_ini_path = QString());
  static void save_options(const rp::dashboard::ThemeOptions& options,
                           const QString& settings_ini_path = QString());

  static constexpr const char* kKeyTheme = "ui/theme";
  static constexpr const char* kKeyAccent = "ui/accent";
  static constexpr const char* kKeyDensity = "ui/density";
  static constexpr const char* kKeyFontScale = "ui/font_scale";

 signals:
  void theme_changed(const rp::dashboard::ThemeOptions& options);

 private:
  struct ThemeCardEntry {
    std::string theme_id;
    QPushButton* button = nullptr;
  };
  struct AccentPresetEntry {
    std::string hex;
    QPushButton* button = nullptr;
  };
  struct DensityEntry {
    rp::dashboard::UiDensity density;
    QPushButton* button = nullptr;
  };

  void build_ui();
  void sync_controls_from_options();
  void update_preview();
  void commit_change(bool persist = true);

  QString settings_ini_path_;
  std::function<rp::dashboard::ThemeOptions()> options_source_;
  rp::dashboard::ThemeOptions options_;
  bool syncing_ = false;

  std::vector<ThemeCardEntry> theme_cards_;
  std::vector<AccentPresetEntry> accent_buttons_;
  std::vector<DensityEntry> density_buttons_;

  QLineEdit* custom_hex_input_ = nullptr;
  QPushButton* reset_accent_btn_ = nullptr;
  QLabel* accent_status_label_ = nullptr;

  QSlider* font_scale_slider_ = nullptr;
  QLabel* font_scale_value_label_ = nullptr;

  QFrame* preview_card_ = nullptr;
};

}  // namespace rp::dashboard::ui

Q_DECLARE_METATYPE(rp::dashboard::ThemeOptions)
