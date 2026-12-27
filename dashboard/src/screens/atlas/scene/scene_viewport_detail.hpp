// Internal style helpers shared by the scene_viewport*.cpp files.
#pragma once

#include <QString>

#include "screens/atlas/common/atlas_style.hpp"

namespace rp::dashboard::atlas_scene::detail_scene_viewport {

// A standalone scene has its own translucent velvet overlays. Once embedded,
// use the host's colors, including subsequent palette and density changes.
inline void set_overlay_style(QWidget* widget, const QString& pattern,
                              const QString& backdrop = {}) {
  widget->setProperty("sceneOverlayPattern", pattern);
  widget->setProperty("sceneOverlayBackdrop", backdrop);
  const auto apply = [widget] {
    auto sheet = widget->property("sceneOverlayPattern").toString();
    const QWidget* host = widget;
    while (host && !host->property(ui::kThemeColorsProperty).isValid() &&
           host->property("theme_id").toString().isEmpty()) {
      host = host->parentWidget();
    }
    if (!host) {
      const auto background = widget->property("sceneOverlayBackdrop").toString();
      if (!background.isEmpty()) sheet.replace("@surface;", background + ";");
      sheet.replace("@border_strong", "#4e3729")
          .replace("@button_bg", "#241914")
          .replace("@button_border", "#4e3729")
          .replace("@button_text", "#f0e2d0")
          .replace("@text;", "#f0e2d0;")
          .replace("@surface_alt", "#1c1410")
          .replace("@selection_bg", "#3d2914")
          .replace("@selection_text", "#f6d37b")
          .replace("@accent;", "#e5b254;");
    }
    atlas::set_style(widget, sheet);
  };
  ui::follow_theme(widget, QStringLiteral("sceneOverlayPalette"), apply);
  apply();
}

inline QString bar_style() {
  return QStringLiteral(
      "QFrame { background: @surface; border: 1px solid @border_strong; "
      "border-radius: @radius_md; } "
      "QPushButton { background: @button_bg; color: @button_text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_caption; } "
      "QPushButton:hover { background: @button_hover; border-color: @border_strong; } "
      "QPushButton:focus { border-color: @accent; } "
      "QPushButton:pressed { background: @selection_bg; color: @selection_text; } "
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; } "
      "QLabel { color: @text_secondary; border: none; background: transparent; }");
}

inline QString active_pill_style() {
  // The disabled breadcrumb identifies the current location.
  return QStringLiteral(
      "QPushButton, QPushButton:disabled { background: @selection_bg; color: @selection_text; "
      "border: 1px solid @accent; border-radius: @radius_sm; padding: @space_xxs @space_md; "
      "font-weight: 600; font-size: @fs_caption; } "
      "QPushButton:enabled:hover { background: @accent_hover; color: @accent_text; }");
}

inline QString muted_toggle_style() {
  return QStringLiteral(
      "QPushButton { background: @surface_alt; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_caption; } "
      "QPushButton:hover { background: @surface_hover; color: @text; }");
}

inline QString compact_nav_style() {
  return QStringLiteral(
      "QPushButton { padding: @space_xxs @space_sm; font-size: @fs_caption; font-weight: 600; }");
}

inline QString hud_style() {
  return QStringLiteral(
      "background: @surface; color: @text; border: 1px solid @border_strong; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; "
      "font-family: monospace; font-size: @fs_caption;");
}

}  // namespace rp::dashboard::atlas_scene::detail_scene_viewport
