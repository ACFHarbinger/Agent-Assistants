#pragma once

// Qt key mapping for the shared contact-sheet triage (#612). Text fields keep
// their own keys so K/H/U/B can still be typed into search boxes.

#include "core/contact_sheet_triage.hpp"
#include "core/screen.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QWidget>

namespace rp::dashboard {

inline bool contact_sheet_typing() {
  QWidget* focus = QApplication::focusWidget();
  return qobject_cast<QLineEdit*>(focus) || qobject_cast<QTextEdit*>(focus) ||
         qobject_cast<QPlainTextEdit*>(focus) || qobject_cast<QAbstractSpinBox*>(focus) ||
         (qobject_cast<QComboBox*>(focus) && qobject_cast<QComboBox*>(focus)->isEditable());
}

inline bool apply_contact_sheet_key(ContactSheetTriage& sheet, QKeyEvent* event,
                                    const std::vector<std::string>& selected = {}) {
  if (event == nullptr || contact_sheet_typing()) return false;
  const bool ctrl = event->modifiers() & Qt::ControlModifier;
  const bool shift = event->modifiers() & Qt::ShiftModifier;
  const auto action = triage_action_for_key(event->key(), ctrl, shift);
  if (action == TriageAction::None) return false;
  return sheet.apply_action(action, selected);
}

inline std::vector<ShortcutHint> contact_sheet_shortcuts(const std::string& category) {
  using rp::dashboard::ShortcutHint;
  return {
      {"K", "Keep the focused or selected frames", category},
      {"H", "Hide the focused or selected frames (recoverable)", category},
      {"U", "Mark the focused or selected frames Uncertain", category},
      {"B", "Mark Bridge: registration only, no composite pixels", category},
      {"Z / Ctrl+Z", "Undo the last triage action (20 steps)", category},
      {"[ / ]", "Move to the previous / next shot", category},
      {"Shift+H", "Show or hide hidden rows", category},
  };
}

}  // namespace rp::dashboard
