// Internal style helpers shared by the scene_viewport*.cpp files.
#pragma once

#include <QString>

namespace rp::dashboard::atlas_scene::detail_scene_viewport {

inline QString velvet_bar_style() {
  return QStringLiteral(
      "QFrame { background: rgba(24, 17, 13, 224); border: 1px solid #4e3729; "
      "border-radius: 7px; } "
      "QPushButton { background: #241914; color: #f0e2d0; border: 1px solid #4e3729; "
      "border-radius: 5px; padding: 3px 9px; font-size: 11px; } "
      "QPushButton:hover { background: #33241b; border-color: #8c6a4a; color: #fff4e4; } "
      "QPushButton:pressed { background: #3d2914; border-color: #e5b254; color: #f6d37b; } "
      "QPushButton:disabled { color: #7c6858; border-color: #36261d; } "
      "QLabel { color: #b79c84; border: none; background: transparent; }");
}

inline QString velvet_active_pill_style() {
  return QStringLiteral(
      "QPushButton, QPushButton:disabled { background: #3d2914; color: #f6d37b; "
      "border: 1px solid #e5b254; border-radius: 5px; padding: 3px 9px; "
      "font-weight: 600; font-size: 11px; } "
      "QPushButton:hover { background: #4c331a; color: #fbe2a1; border-color: #f6d37b; }");
}

inline QString velvet_muted_toggle_style() {
  return QStringLiteral(
      "QPushButton { background: #1c1410; color: #a7927e; border: 1px solid #3c2a20; "
      "border-radius: 5px; padding: 3px 9px; font-size: 11px; } "
      "QPushButton:hover { background: #2d2019; border-color: #7c5e44; color: #f0e2d0; }");
}

inline QString velvet_compact_nav_style() {
  return QStringLiteral(
      "QPushButton { background: #241914; color: #f0e2d0; border: 1px solid #4e3729; "
      "border-radius: 5px; padding: 3px 6px; font-size: 11px; font-weight: 600; } "
      "QPushButton:hover { background: #33241b; border-color: #e5b254; color: #f6d37b; }");
}

inline QString velvet_hud_style() {
  return QStringLiteral(
      "background: rgba(24, 17, 13, 212); color: #f0e2d0; "
      "border: 1px solid #4e3729; border-radius: 5px; padding: 4px 8px; "
      "font-family: monospace; font-size: 11px;");
}

}  // namespace rp::dashboard::atlas_scene::detail_scene_viewport
