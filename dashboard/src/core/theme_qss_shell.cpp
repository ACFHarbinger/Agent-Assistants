// The application stylesheet's text, second half: header, banner, stat cards, task tray, status bar, toast, item views.
// @name is replaced by stylesheet_for_theme(); the two halves are joined as they stand, so a
// rule may be moved between them only together with its line break.
#include "core/theme_detail.hpp"

namespace rp::dashboard::detail_theme {

const char* qss_shell() {
  // Carries on where qss_controls() stops, so the first rule starts on the opening line.
  return R"(      /* Header bar & navigation */
      QFrame#headerBar { border-bottom: 1px solid @header_border; background: @surface; }
      QFrame#headerBar QPushButton { padding: 4px 9px; }
      QPushButton#headerNavBtn, QFrame#headerBar QPushButton#headerNavBtn {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 4px 6px; font-weight: 600;
      }
      QPushButton#headerNavBtn:hover, QFrame#headerBar QPushButton#headerNavBtn:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#headerNavBtn:focus, QFrame#headerBar QPushButton#headerNavBtn:focus {
        border: @focus_width solid @focus_ring; color: @text;
      }
      QPushButton#headerNavBtn:disabled, QFrame#headerBar QPushButton#headerNavBtn:disabled {
        background: @bg; color: @disabled_text; border: 1px solid @border;
      }
      QFrame#offlineBanner {
        background: @banner_bg; border-bottom: 1px solid @banner_border;
      }
      QFrame#offlineBanner QLabel { background: transparent; color: @banner_text; font-weight: bold; }
      QLabel#mutedLabel { background: transparent; border: none; color: @muted; }
      QLabel#statValue {
        background: transparent; border: none; color: @text; font-size: @fs_display; font-weight: bold;
      }
      QLabel#statCaption { background: transparent; border: none; color: @muted; font-size: @fs_caption; }
      QLabel#statSub { background: transparent; border: none; color: @muted; font-size: @fs_micro; }
      QPushButton#statCard {
        background: @surface; color: @text; border: 1px solid @border; border-radius: @radius_md;
        padding: 0px; text-align: left; font-weight: normal;
      }
      QPushButton#statCard:hover { background: @surface_hover; border: 1px solid @accent; color: @text; }
      QPushButton#statCard:focus { border: @focus_width solid @focus_ring; color: @text; }
      QFrame#pipelineRow {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#taskTray {
        background: @surface; border: 1px solid @border; border-radius: @radius_md;
      }
      QFrame#taskTray QScrollArea, QWidget#taskTrayViewport,
      QWidget#taskTrayBody, QWidget#taskTrayTitleBar {
        background: transparent; border: none;
      }
      QPushButton#taskTrayHeader, QFrame#headerBar QPushButton#taskTrayHeader {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; text-align: left; font-weight: 600; padding: 4px 10px;
      }
      QPushButton#taskTrayHeader:hover, QFrame#headerBar QPushButton#taskTrayHeader:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#taskTrayHeader:focus, QFrame#headerBar QPushButton#taskTrayHeader:focus {
        border: @focus_width solid @focus_ring; color: @text;
      }
      QLabel#taskTrayTitle {
        background: transparent; border: none; color: @text;
        font-weight: bold; font-size: @fs_body; padding: 2px 4px;
      }
      QPushButton#taskTrayClose {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-radius: @radius_sm; padding: 1px 5px; font-weight: bold;
      }
      QPushButton#taskTrayClose:hover {
        background: @surface_hover; color: @text; border: 1px solid @border;
      }
      QFrame#taskTrayRow {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#taskTrayRow:hover {
        border: 1px solid @accent;
      }
      QFrame#taskTrayRow QLabel {
        background: transparent; border: none; color: @text;
      }
      QLabel#taskTraySection {
        background: transparent; border: none; color: @muted;
        font-size: @fs_caption; font-weight: bold; padding-top: 4px;
      }
      QLabel#taskTrayMeta, QFrame#taskTrayRow QLabel#taskTrayMeta {
        background: transparent; border: none; color: @muted; font-size: @fs_caption;
      }
      QPushButton#taskTrayFooter {
        background: @surface_alt; color: @accent; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 10px; font-weight: 600;
      }
      QPushButton#taskTrayFooter:hover {
        background: @accent; color: @accent_text; border: 1px solid @accent;
      }
      QFrame#screen_status_strip {
        background: @surface; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#screen_status_strip[statusState="loading"] {
        background: @surface; border: 1px solid @info;
      }
      QFrame#screen_status_strip[statusState="empty"] {
        background: @surface_alt; border: 1px solid @border;
      }
      QFrame#screen_status_strip[statusState="error"] {
        background: @banner_bg; border: 1px solid @error;
      }
      QFrame#screen_status_strip QLabel {
        background: transparent; border: none; color: @text;
      }
      QFrame#screen_status_strip[statusState="error"] QLabel {
        color: @banner_text;
      }
      QFrame#persistentStatusBar {
        background: @surface; border-top: 1px solid @border;
      }
      QFrame#persistentStatusBar QLabel {
        background: transparent; color: @muted; font-size: @fs_caption;
      }
      QPushButton#statusPill {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill:hover { border: 1px solid @accent; background: @surface_hover; }
      QPushButton#statusPill:focus { border: @focus_width solid @focus_ring; }
      QPushButton#statusPill[pillTone="ok"], QLabel[pillTone="ok"] {
        background: @ok_bg; border: 1px solid @ok; color: @ok;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="warn"], QLabel[pillTone="warn"] {
        background: @warn_bg; border: 1px solid @warn; color: @warn;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="error"], QLabel[pillTone="error"] {
        background: @error_bg; border: 1px solid @error; color: @error;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="info"], QLabel[pillTone="info"] {
        background: @info_bg; border: 1px solid @info; color: @info;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="muted"], QLabel[pillTone="muted"] {
        background: @stock_surface_alt; border: 1px solid @stock_border_strong; color: @stock_muted;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QLabel#serverHostWarning {
        border: 1px solid @warn; border-radius: @radius_sm; color: @warn;
        background: @warn_bg; padding: 6px 8px;
      }
      QFrame#toastOverlay {
        background: @surface; border: 1px solid @border; border-radius: @radius_md;
      }
      QFrame#toastOverlay[toastSeverity="ok"] { border: 1px solid @ok; }
      QFrame#toastOverlay[toastSeverity="error"] { background: @banner_bg; border: 1px solid @error; }
      QFrame#toastOverlay QLabel { background: transparent; border: none; color: @text; }
      QFrame#toastOverlay[toastSeverity="error"] QLabel { color: @banner_text; }
      QPushButton#toastCloseBtn { padding: 2px 0px; font-weight: 700; }
      QProgressBar {
        background: @surface_alt; border: 1px solid @border; border-radius: 3px; color: @text;
        text-align: center;
      }
      QProgressBar::chunk { background: @accent; border-radius: 2px; }
      QTabBar { background: @canvas; }
      QTabBar::tab {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-bottom: 2px solid transparent; border-radius: @radius_sm;
        padding: @btn_pad; margin-right: 2px; font-weight: 600;
      }
      QTabBar::tab:hover { background: @surface_alt; color: @text; }
      QTabBar::tab:selected {
        background: @surface_hover; color: @text; border-bottom: 2px solid @accent;
      }
      QTabBar::tab:focus { border: @focus_width solid @focus_ring; }
      QTabWidget::pane { border: 1px solid @border; background: @canvas; border-radius: @radius_sm; }
      QStatusBar, QStatusBar QLabel { background: @canvas; color: @muted; }
      QSplitter::handle { background: @border; width: 3px; height: 3px; }
      QSplitter::handle:hover { background: @accent; }
      QTreeWidget::item, QListWidget::item, QTableWidget::item {
        min-height: @row_height;
      }
      QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected {
        background: @selection_bg; color: @selection_text;
      }
      QTreeWidget::item:hover, QListWidget::item:hover { background: @surface_hover; }
      QFrame#navDeskRule { background: @surface_alt; border: none; }
      QFrame#navDeskRuleLine { background: @border; border: none; }
      QMenu { background: @surface; color: @text; border: 1px solid @border_strong; }
      QFrame#jobListPanel { background: @surface; border: 1px solid @border_strong; }
      QFrame#jobListRow { background: transparent; border: none; }
      QMenu::item:selected { background: @selection_bg; color: @selection_text; }
      QToolTip { background: @surface; color: @text; border: 1px solid @border_strong; }
      QScrollBar:vertical { background: @canvas; width: 10px; margin: 0; }
      QScrollBar::handle:vertical { background: @border_strong; min-height: 24px; border-radius: 4px; }
      QScrollBar:horizontal { background: @canvas; height: 10px; margin: 0; }
      QScrollBar::handle:horizontal { background: @border_strong; min-width: 24px; border-radius: 4px; }
      QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
      QCheckBox { background: transparent; spacing: 6px; }
      QCheckBox::indicator {
        width: 14px; height: 14px; border: 1px solid @muted;
        border-radius: 3px; background: @surface_alt;
      }
      QCheckBox::indicator:hover, QCheckBox::indicator:focus { border: 2px solid @accent; }
      QCheckBox::indicator:checked { background: @accent; border: 1px solid @accent; }
      QCheckBox::indicator:disabled { background: @disabled_bg; border: 1px solid @disabled_text; }
      QCheckBox::indicator:checked:disabled { background: @disabled_text; }
      QComboBox QAbstractItemView {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        selection-background-color: @selection_bg; selection-color: @selection_text;
      }
      QSlider::groove:horizontal {
        height: 4px; background: @border_strong; border-radius: 2px;
      }
      QSlider::sub-page:horizontal {
        background: @accent; border-radius: 2px;
      }
      QSlider::handle:horizontal {
        background: @accent; border: 2px solid @surface; width: 14px; height: 14px;
        margin: -6px 0; border-radius: 8px;
      }
      QSlider::handle:horizontal:hover { background: @accent_hover; }

      /* Text roles, key caps and the command palette */
      QLabel[textRole="title"] { font-size: @fs_title; font-weight: 700; }
      QLabel[textRole="section"] { font-weight: 700; }
      QLabel[onSurface="true"] { background: transparent; }
      QLabel[keycap="true"] {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_xs; padding: @space_xs @space_md;
        font-family: monospace; font-size: @fs_small; font-weight: 700;
      }
      QLineEdit#paletteSearch { font-size: @fs_title; padding: @space_md @space_lg; }
    )";
}

}  // namespace rp::dashboard::detail_theme
