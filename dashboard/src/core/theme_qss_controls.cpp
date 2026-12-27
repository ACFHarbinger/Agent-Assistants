// The application stylesheet's text, first half: base widgets, cards, buttons and their roles, tones, provenance.
// @name is replaced by stylesheet_for_theme(); the two halves are joined as they stand, so a
// rule may be moved between them only together with its line break.
#include "core/theme_detail.hpp"

namespace rp::dashboard::detail_theme {

const char* qss_controls() {
  return R"(
      QMainWindow, QWidget {
        background: @canvas; color: @text; font-size: @fs_body;
        selection-background-color: @selection_bg; selection-color: @selection_text;
      }
      QStackedWidget, QScrollArea, QAbstractScrollArea { background: @canvas; border: none; }
      QTreeWidget, QLineEdit, QComboBox, QPlainTextEdit, QListWidget, QTableWidget, QSpinBox,
      QTextEdit {
        background: @surface_alt; border: 1px solid @border_strong; padding: @input_pad;
        border-radius: @radius_sm; color: @text;
        selection-background-color: @selection_bg; selection-color: @selection_text;
      }
      QTreeWidget:focus, QLineEdit:focus, QComboBox:focus, QPlainTextEdit:focus,
      QListWidget:focus, QTableWidget:focus, QSpinBox:focus, QTextEdit:focus {
        border: @focus_width solid @focus_ring;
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
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
        padding: @btn_pad; border-radius: @radius_sm; font-weight: 600;
      }
      QPushButton:hover {
        background: @button_hover; border: 1px solid @accent; color: @button_text;
      }
      QPushButton:pressed { background: @button_pressed; }
      QPushButton:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QPushButton:focus { border: @focus_width solid @focus_ring; }

      QToolButton#extractStripHold {
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
        padding: @btn_pad; padding-right: 26px; border-radius: @radius_sm; font-weight: 600;
      }
      QToolButton#extractStripHold:hover { background: @button_hover; border: 1px solid @accent; }
      QToolButton#extractStripHold:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QToolButton#extractStripHold::menu-button {
        width: 20px; border-left: 1px solid @button_border;
      }

      QPushButton[role="secondary"] {
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
      }
      QPushButton[role="secondary"]:hover {
        background: @button_hover; border: 1px solid @accent; color: @button_text;
      }
      QPushButton[role="secondary"]:focus { border: @focus_width solid @focus_ring; }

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
        border: @focus_width solid @focus_ring; color: @text;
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
        border: @focus_width solid @focus_ring;
      }
      QPushButton[role="danger"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton#inspectorDrawerClose {
        padding: 0px; font-weight: 700;
      }
      QPushButton#inspectorDrawerClose:focus {
        border: @focus_width solid @focus_ring;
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
        border: @focus_width solid @focus_ring;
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
        border: @focus_width solid @focus_ring; color: @text;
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
        border: @focus_width solid @focus_ring;
      }
      QPushButton#accentSwatch[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }

      /* A button that stays down: a toggle in a bar, a tab over a panel. One look when on,
         whatever it switches. A screen asks for it with role="toggle". */
      QPushButton[role="toggle"] {
        background: @surface_alt; color: @text_secondary; border: 1px solid @border_strong;
        border-radius: @radius_md; font-weight: 600;
      }
      QPushButton[role="toggle"]:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton[role="toggle"]:checked {
        background: @accent_soft; color: @text; border: 1px solid @accent;
      }
      QPushButton[role="toggle"]:focus {
        border: @focus_width solid @focus_ring; color: @text;
      }
      QPushButton[role="toggle"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      /* Small buttons. compact="true" makes one button small. A bar of controls over a
         screen or a panel makes all of its buttons one size: bar="true", or bar="compact"
         where room is short. */
      QPushButton[compact="true"] { padding: @space_xxs @space_sm; font-size: @fs_caption; }
      QFrame[bar="true"], QFrame[bar="compact"] {
        background: @surface; border: 1px solid @border; border-radius: @radius_md;
      }
      QFrame[bar="true"] QPushButton, QFrame[bar="true"] QToolButton {
        padding: @space_xs @space_lg; font-size: @fs_small;
      }
      QFrame[bar="compact"] QPushButton, QFrame[bar="compact"] QToolButton {
        padding: @space_xxs @space_sm; font-size: @fs_caption;
      }
      QFrame[bar="true"] QToolButton, QFrame[bar="compact"] QToolButton {
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
        border-radius: @radius_sm; font-weight: 600;
      }
      QFrame[bar="true"] QToolButton:hover, QFrame[bar="compact"] QToolButton:hover {
        background: @button_hover; border: 1px solid @accent;
      }
      QFrame[bar="true"] QToolButton:focus, QFrame[bar="compact"] QToolButton:focus {
        border: @focus_width solid @focus_ring;
      }
      QFrame[bar="true"] QToolButton::menu-indicator,
      QFrame[bar="compact"] QToolButton::menu-indicator { image: none; }
      QFrame[bar="true"] QLabel, QFrame[bar="compact"] QLabel { background: transparent; }

      /* Text tones for labels, small print, framed notices and image placeholders */
      QLabel[tone="muted"] { color: @muted; }
      QLabel[tone="secondary"] { color: @text_secondary; }
      QLabel[tone="ok"] { color: @ok; }
      QLabel[tone="warn"] { color: @warn; }
      QLabel[tone="error"] { color: @error; }
      QLabel[tone="info"] { color: @info; }
      QLabel[caption="true"] { font-size: @fs_caption; }
      QLabel[boxed="true"] { border: 1px solid @border; border-radius: @radius_sm; padding: 6px; }
      QLabel[boxed="true"][tone="warn"] { border: 1px solid @warn; }
      QLabel[boxed="true"][tone="error"] { border: 1px solid @error; }
      QLabel[tagChip="true"] { border: 1px solid @border_strong; border-radius: 3px; padding: 1px 4px; }
      QToolButton#reviewCell { border: 2px solid @border_strong; border-radius: 4px; padding: 2px; }
      QToolButton#reviewCell[unreviewed="true"] { border: 2px solid @info; }
      QToolButton#reviewCell:checked, QToolButton#reviewCell:focus { border: @focus_width solid @focus_ring; }
      QLabel[imageWell="empty"] { background: @surface_alt; color: @muted; }
      QLabel[imageWell="missing"] { background: @warn_bg; color: @warn; border: 1px dashed @warn; }

      /* Provenance badges */
      QLabel[provenance="measured"] {
        background: @info_bg; color: @info; border: 1px solid @info;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_micro; font-weight: 700;
      }
      QLabel[provenance="estimated"] {
        background: @est_bg; color: @est; border: 1px solid @est;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_micro; font-weight: 700;
      }
      QLabel[provenance="unknown"] {
        background: @stock_surface_alt; color: @stock_muted; border: 1px solid @stock_border_strong;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_micro; font-weight: 700;
      }

)";
}

}  // namespace rp::dashboard::detail_theme
