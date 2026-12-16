#include "core/theme.hpp"
#include "core/theme_detail.hpp"

namespace rp::dashboard {
using namespace detail_theme;

std::string stylesheet_for_theme(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const ThemePalette& p = palette_for(opts.theme_id);
  const bool is_light = (opts.theme_id == "parchment");
  const DensityMetrics dm = metrics_for_density(opts.density);
  const double scale = opts.font_scale;

  auto px = [scale](int base) {
    return std::to_string(std::max(8, static_cast<int>(std::llround(base * scale)))) + "px";
  };
  auto raw_px = [](int v) { return std::to_string(v) + "px"; };

  // Resolve effective accent tokens (base theme default or override).
  std::string accent = p.accent;
  std::string accent_hover = p.accent_hover;
  std::string accent_soft = p.accent_soft;
  std::string accent_text = p.accent_text;

  if (!opts.accent_override.empty()) {
    accent = opts.accent_override;
    bool matched_preset = false;
    for (const auto& preset : accent_presets()) {
      if (accent == preset.hex) {
        accent_hover = preset.hover_hex;
        accent_soft = is_light ? preset.soft_light_hex : preset.soft_dark_hex;
        matched_preset = true;
        break;
      }
    }
    Rgb accent_rgb{};
    if (parse_hex_rgb(accent, accent_rgb)) {
      if (!matched_preset) {
        Rgb bg_rgb{};
        parse_hex_rgb(p.bg, bg_rgb);
        accent_hover = is_light ? format_hex_rgb(blend_rgb(accent_rgb, {0, 0, 0}, 0.16))
                                : format_hex_rgb(blend_rgb(accent_rgb, {255, 255, 255}, 0.20));
        accent_soft = is_light ? format_hex_rgb(blend_rgb({255, 255, 255}, accent_rgb, 0.15))
                               : format_hex_rgb(blend_rgb(bg_rgb, accent_rgb, 0.22));
      }
      // Choose high-contrast foreground for bright custom/preset accents.
      accent_text = (relative_luminance(accent_rgb) > 0.36) ? "#090e1a" : "#ffffff";
    }
  }

  const std::string btn_pad = raw_px(dm.btn_pad_v) + " " + raw_px(dm.btn_pad_h);
  const std::string input_pad = raw_px(std::max(3, dm.btn_pad_v - 1)) + " " +
                                raw_px(std::max(6, dm.btn_pad_h - 3));
  const std::string card_pad = raw_px(dm.card_pad);
  const std::string row_height = raw_px(dm.row_height);
  const std::string radius_sm = raw_px(std::max(4, dm.radius - 2));
  const std::string radius_md = raw_px(dm.radius);
  const std::string danger_hover_text = "#ffffff";

  // Placeholders are @token so they never collide with QSS braces.
  const char* tmpl = R"(
      QMainWindow, QWidget { background: @bg; color: @text; font-size: @fs_base; }
      QStackedWidget, QScrollArea, QAbstractScrollArea { background: @bg; border: none; }
      QTreeWidget, QLineEdit, QComboBox, QPlainTextEdit, QListWidget, QTableWidget, QSpinBox,
      QTextEdit {
        background: @surface_alt; border: 1px solid @border_strong; padding: @input_pad;
        border-radius: @radius_sm; color: @text;
        selection-background-color: @accent_soft; selection-color: @text;
      }
      QTreeWidget:focus, QLineEdit:focus, QComboBox:focus, QPlainTextEdit:focus,
      QListWidget:focus, QTableWidget:focus, QSpinBox:focus, QTextEdit:focus {
        border: 2px solid @accent;
      }
      QHeaderView::section {
        background: @section; color: @text_secondary; border: 1px solid @border;
        padding: 5px 8px; font-weight: bold;
      }
      QGroupBox {
        border: 1px solid @border; border-radius: @radius_md; margin-top: 12px;
        padding: @card_pad; font-weight: bold; color: @text; background: @surface;
      }
      QGroupBox::title {
        subcontrol-origin: margin; left: 10px; padding: 0 6px; color: @text_secondary;
      }

      /* References cards use the active palette, including live accent changes. */
      QPushButton#libraryCard, QPushButton#libraryThumbnail {
        padding: 0; border: 2px solid @border; background: @surface;
      }
      QPushButton#libraryCard:checked, QPushButton#libraryThumbnail:checked,
      QPushButton#libraryCard:focus, QPushButton#libraryThumbnail:focus,
      QPushButton#libraryCard:hover, QPushButton#libraryThumbnail:hover {
        border: 2px solid @accent; background: @accent_soft;
      }
      QLabel#libraryName, QLabel#libraryHeading { background: transparent; font-weight: bold; }
      QLabel#libraryStats { color: @muted; }
      QLabel#libraryCover, QLabel[libraryImage="true"] {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm; color: @muted;
      }
      QLabel#libraryBadge, QLabel#libraryTag {
        background: @section; color: @text; border-radius: @radius_sm; font-size: @fs_caption;
      }
      QLabel#libraryTag, QPushButton#libraryReferences { padding: 1px 6px; }

      /* Semantic cards */
      QFrame[card="true"] {
        background: @surface; border: 1px solid @border; border-radius: 10px;
        padding: @card_pad;
      }

      /* Semantic buttons: default QPushButton is neutral Secondary */
      QPushButton {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        padding: @btn_pad; border-radius: @radius_sm; font-weight: 600;
      }
      QPushButton:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton:pressed { background: @bg; }
      QPushButton:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QPushButton:focus { border: 2px solid @accent; }

      QPushButton[role="secondary"] {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
      }
      QPushButton[role="secondary"]:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton[role="secondary"]:focus { border: 2px solid @accent; }

      QPushButton[role="primary"] {
        background: @accent; color: @accent_text; border: 1px solid @accent;
      }
      QPushButton[role="primary"]:hover {
        background: @accent_hover; border: 1px solid @accent_hover; color: @accent_text;
      }
      QPushButton[role="primary"]:focus {
        border: 2px solid @text;
      }
      QPushButton[role="primary"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton[role="ghost"] {
        background: transparent; color: @text_secondary; border: 1px solid transparent;
      }
      QPushButton[role="ghost"]:hover {
        background: @surface_hover; color: @text; border: 1px solid @border;
      }
      QPushButton[role="ghost"]:focus {
        border: 2px solid @accent; color: @text;
      }
      QPushButton[role="ghost"]:disabled {
        background: transparent; color: @disabled_text; border: 1px solid transparent;
      }

      QPushButton[role="danger"] {
        background: @error_bg; color: @danger_text; border: 1px solid @error;
      }
      QPushButton[role="danger"]:hover {
        background: @error; color: @danger_hover_text; border: 1px solid @error;
      }
      QPushButton[role="danger"]:focus {
        border: 2px solid @accent;
      }
      QPushButton[role="danger"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton#inspectorDrawerClose {
        padding: 0px; font-weight: 700;
      }
      QPushButton#inspectorDrawerClose:focus {
        border: 2px solid @accent;
      }

      /* Theme Studio controls */
      QPushButton#themeCard {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_md; padding: 6px 6px; text-align: left; font-weight: 600;
      }
      QPushButton#themeCard:hover {
        background: @surface_hover; border: 1px solid @accent;
      }
      QPushButton#themeCard:focus {
        border: 2px solid @accent;
      }
      QPushButton#themeCard[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }
      QPushButton#densityBtn {
        background: @surface_alt; color: @text_secondary; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 10px; font-weight: 600;
      }
      QPushButton#densityBtn:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#densityBtn:focus {
        border: 2px solid @accent; color: @text;
      }
      QPushButton#densityBtn[selected="true"] {
        background: @accent_soft; color: @text; border: 1px solid @accent;
      }
      QPushButton#accentSwatch {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 8px; font-weight: 600;
      }
      QPushButton#accentSwatch:hover {
        background: @surface_hover; border: 1px solid @accent;
      }
      QPushButton#accentSwatch:focus {
        border: 2px solid @accent;
      }
      QPushButton#accentSwatch[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }

      /* Provenance badges */
      QLabel[provenance="measured"] {
        background: @info_bg; color: @info; border: 1px solid @info;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }
      QLabel[provenance="estimated"] {
        background: @est_bg; color: @est; border: 1px solid @est;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }
      QLabel[provenance="unknown"] {
        background: @surface_alt; color: @muted; border: 1px solid @border_strong;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }

      /* Header bar & navigation */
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
        border: 2px solid @accent; color: @text;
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
        background: transparent; border: none; color: @text; font-size: @fs_stat_val; font-weight: bold;
      }
      QLabel#statCaption { background: transparent; border: none; color: @muted; font-size: @fs_caption; }
      QLabel#statSub { background: transparent; border: none; color: @muted; font-size: @fs_sub; }
      QPushButton#statCard {
        background: @surface; color: @text; border: 1px solid @border; border-radius: @radius_md;
        padding: 0px; text-align: left; font-weight: normal;
      }
      QPushButton#statCard:hover { background: @surface_hover; border: 1px solid @accent; color: @text; }
      QPushButton#statCard:focus { border: 2px solid @accent; color: @text; }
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
        border: 2px solid @accent; color: @text;
      }
      QLabel#taskTrayTitle {
        background: transparent; border: none; color: @text;
        font-weight: bold; font-size: @fs_base; padding: 2px 4px;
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
      QPushButton#statusPill:focus { border: 2px solid @accent; }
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
        background: @surface_alt; border: 1px solid @border_strong; color: @muted;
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
      QTabBar { background: @bg; }
      QTabBar::tab {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-bottom: 2px solid transparent; border-radius: @radius_sm;
        padding: @btn_pad; margin-right: 2px; font-weight: 600;
      }
      QTabBar::tab:hover { background: @surface_alt; color: @text; }
      QTabBar::tab:selected {
        background: @surface_hover; color: @text; border-bottom: 2px solid @accent;
      }
      QTabBar::tab:focus { border: 1px solid @accent; }
      QTabWidget::pane { border: 1px solid @border; background: @bg; border-radius: @radius_sm; }
      QStatusBar, QStatusBar QLabel { background: @bg; color: @muted; }
      QSplitter::handle { background: @border; width: 3px; height: 3px; }
      QSplitter::handle:hover { background: @accent; }
      QTreeWidget::item, QListWidget::item, QTableWidget::item {
        min-height: @row_height;
      }
      QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected {
        background: @accent_soft; color: @text;
      }
      QTreeWidget::item:hover, QListWidget::item:hover { background: @surface_hover; }
      QMenu { background: @surface; color: @text; border: 1px solid @border_strong; }
      QMenu::item:selected { background: @accent_soft; color: @text; }
      QToolTip { background: @surface; color: @text; border: 1px solid @border_strong; }
      QScrollBar:vertical { background: @bg; width: 10px; margin: 0; }
      QScrollBar::handle:vertical { background: @border_strong; min-height: 24px; border-radius: 4px; }
      QScrollBar:horizontal { background: @bg; height: 10px; margin: 0; }
      QScrollBar::handle:horizontal { background: @border_strong; min-width: 24px; border-radius: 4px; }
      QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
      QCheckBox { background: transparent; spacing: 6px; }
      QCheckBox::indicator {
        width: 14px; height: 14px; border: 1px solid @muted;
        border-radius: 3px; background: @surface_alt;
      }
      QCheckBox::indicator:hover, QCheckBox::indicator:focus { border: 1px solid @accent; }
      QCheckBox::indicator:checked { background: @accent; border: 1px solid @accent; }
      QCheckBox::indicator:disabled { background: @disabled_bg; border: 1px solid @disabled_text; }
      QCheckBox::indicator:checked:disabled { background: @disabled_text; }
      QComboBox QAbstractItemView {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        selection-background-color: @accent_soft; selection-color: @text;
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
    )";

  std::string out = tmpl;
  // Longer tokens first so shorter prefixes cannot eat longer token names.
  out = replace_all(out, "@danger_hover_text", danger_hover_text);
  out = replace_all(out, "@danger_text", p.danger_text);
  out = replace_all(out, "@fs_stat_val", px(22));
  out = replace_all(out, "@fs_caption", px(11));
  out = replace_all(out, "@fs_sub", px(10));
  out = replace_all(out, "@fs_base", px(13));
  out = replace_all(out, "@row_height", row_height);
  out = replace_all(out, "@input_pad", input_pad);
  out = replace_all(out, "@card_pad", card_pad);
  out = replace_all(out, "@btn_pad", btn_pad);
  out = replace_all(out, "@radius_sm", radius_sm);
  out = replace_all(out, "@radius_md", radius_md);
  out = replace_all(out, "@accent_hover", accent_hover);
  out = replace_all(out, "@accent_soft", accent_soft);
  out = replace_all(out, "@accent_text", accent_text);
  out = replace_all(out, "@accent", accent);
  out = replace_all(out, "@disabled_bg", p.disabled_bg);
  out = replace_all(out, "@disabled_text", p.disabled_text);
  out = replace_all(out, "@header_border", p.header_border);
  out = replace_all(out, "@banner_bg", p.banner_bg);
  out = replace_all(out, "@banner_border", p.banner_border);
  out = replace_all(out, "@banner_text", p.banner_text);
  out = replace_all(out, "@surface_hover", p.surface_hover);
  out = replace_all(out, "@surface_alt", p.bg_input);
  out = replace_all(out, "@surface", p.bg_raised);
  out = replace_all(out, "@border_strong", p.border_strong);
  out = replace_all(out, "@border", p.border);
  out = replace_all(out, "@text_secondary", p.text_secondary);
  out = replace_all(out, "@text", p.text);
  out = replace_all(out, "@bg_sidebar", p.bg_sidebar);
  out = replace_all(out, "@bg", p.bg);
  out = replace_all(out, "@raised", p.bg_raised);
  out = replace_all(out, "@input", p.bg_input);
  out = replace_all(out, "@section", p.header_section);
  out = replace_all(out, "@muted", p.text_muted);
  out = replace_all(out, "@ok_bg", p.ok_bg);
  out = replace_all(out, "@ok", p.ok);
  out = replace_all(out, "@warn_bg", p.warn_bg);
  out = replace_all(out, "@warn", p.warn);
  out = replace_all(out, "@error_bg", p.error_bg);
  out = replace_all(out, "@error", p.error);
  out = replace_all(out, "@info_bg", p.info_bg);
  out = replace_all(out, "@info", p.info);
  out = replace_all(out, "@est_bg", p.est_bg);
  out = replace_all(out, "@est", p.est);
  (void)p.label;
  return out;
}

}  // namespace rp::dashboard
