// Internal helpers shared by the atlas_decisions_panel*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_decisions_panel.hpp"

#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "net/api_client.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_decisions_panel {

inline constexpr const char* kScreenId = "atlas";
inline constexpr const char* kEntityIdKey = "decisions_entity_id";
inline constexpr const char* kDateFromKey = "decisions_date_from";
inline constexpr const char* kDateToKey = "decisions_date_to";
inline constexpr const char* kCanonRulesOnlyKey = "decisions_canon_rules_only";
inline constexpr size_t kInitialRenderLimit = 30;
inline constexpr size_t kRenderPageStep = 30;

inline QString pill_btn_style() {
  return QStringLiteral(
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; color: @accent; border-color: @accent; }"
      "QPushButton:checked { background: @selection_bg; color: @selection_text; border-color: @accent; }");
}

inline QString entity_chip_style() {
  return QStringLiteral(
      "QPushButton { background: #2c1e2f; color: #f0b8ff; border: 1px solid #764c8a; "
      "border-radius: 9px; padding: 2px 8px; font-size: 10px; font-weight: bold; }"
      "QPushButton:hover { background: #3f2a44; border-color: #e5b254; }");
}

inline QString elide_text(const QString& s, int max_chars) {
  if (s.size() <= max_chars) return s;
  return s.left(max_chars - 1) + QStringLiteral("…");
}

}  // namespace detail_atlas_decisions_panel

}  // namespace rp::dashboard::atlas_shell
