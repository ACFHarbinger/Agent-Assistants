// Internal helpers shared by the atlas_changes_panel*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_changes_panel.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <utility>

#include "net/api_client.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_changes_panel {

inline constexpr const char* kScreenId = "atlas";
inline constexpr const char* kSinceFilterKey = "changes_since";
inline constexpr const char* kShowEntitylessKey = "changes_show_entityless";
inline constexpr const char* kEntityIdKey = "changes_entity_id";
inline constexpr const char* kEntityKindKey = "changes_entity_kind";
inline constexpr const char* kAuthorKey = "changes_author";
inline constexpr const char* kFileCategoryKey = "changes_file_category";
inline constexpr const char* kDefaultSince = "HEAD~20";

inline constexpr std::array<const char*, 4> kDateWindowFallbacks = {
    "HEAD~200",
    "HEAD~50",
    "HEAD~10",
    "HEAD~1",
};

inline QString preset_btn_style() {
  return QStringLiteral(
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; color: @accent; border-color: @accent; }");
}

inline QString filter_pill_style() {
  return QStringLiteral(
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; color: @accent; border-color: @accent; }"
      "QPushButton:checked { background: @selection_bg; color: @selection_text; border-color: @accent; }");
}

inline QString entityless_toggle_style() {
  return QStringLiteral(
      "QPushButton { background: @button_bg; color: @muted; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; color: @text; border-color: @button_border; }"
      "QPushButton:checked { background: @selection_bg; color: @selection_text; border-color: @accent; }");
}

inline QString elide_chip_text(const QString& text, int max_chars = 22) {
  if (text.size() <= max_chars) return text;
  return text.left(max_chars - 1) + QStringLiteral("…");
}

inline QString entity_chip_style(const std::string& kind) {
  if (kind == "character") {
    return QStringLiteral(
        "QPushButton { background: #2c1e2f; color: #f0b8ff; border: 1px solid #764c8a; "
        "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: bold; }"
        "QPushButton:hover { background: #3f2a44; border-color: #e5b254; }");
  }
  if (kind == "building") {
    return QStringLiteral(
        "QPushButton { background: #193136; color: #9ce6f5; border: 1px solid #3f8291; "
        "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: bold; }"
        "QPushButton:hover { background: #23454d; border-color: #e5b254; }");
  }
  if (kind == "faction") {
    return QStringLiteral(
        "QPushButton { background: #26291a; color: #d9e89b; border: 1px solid #6b7a34; "
        "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: bold; }"
        "QPushButton:hover { background: #373c24; border-color: #e5b254; }");
  }
  // Default: region
  return QStringLiteral(
      "QPushButton { background: #262038; color: #d2c4ff; border: 1px solid #625096; "
      "border-radius: 9px; padding: 2px 8px; font-size: 11px; font-weight: bold; }"
      "QPushButton:hover { background: #352c4f; border-color: #e5b254; }");
}

}  // namespace detail_atlas_changes_panel

}  // namespace rp::dashboard::atlas_shell
