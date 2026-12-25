#pragma once

// Keyboard-first contact-sheet triage shared by Extract Gallery, Deduplicator
// and Stitch (#612). Qt-free: screens map their own key events onto these
// actions. Hidden rows stay in the ledger and can be restored.

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rp::dashboard {

enum class TriageMark { Unmarked, Keep, Hide, Uncertain, Bridge };

enum class TriageAction {
  None,
  Keep,
  Hide,
  Uncertain,
  Bridge,
  Undo,
  PrevShot,
  NextShot,
  ToggleHidden,
};

struct TriageRow {
  std::string id;
  std::string shot_id;
  TriageMark mark = TriageMark::Unmarked;
};

struct TriageChange {
  std::string id;
  TriageMark before = TriageMark::Unmarked;
  TriageMark after = TriageMark::Unmarked;
};

struct TriageUndo {
  std::vector<TriageChange> changes;
};

// Portable key ids. Screens pass Qt::Key_* values; tests pass the same ints.
inline constexpr int kTriageKeyK = 0x4b;
inline constexpr int kTriageKeyH = 0x48;
inline constexpr int kTriageKeyU = 0x55;
inline constexpr int kTriageKeyB = 0x42;
inline constexpr int kTriageKeyZ = 0x5a;
inline constexpr int kTriageKeyBracketLeft = 0x5b;
inline constexpr int kTriageKeyBracketRight = 0x5d;

inline constexpr std::size_t kTriageUndoLimit = 20;

const char* triage_mark_label(TriageMark mark);
TriageAction triage_action_for_key(int key, bool ctrl, bool shift);
TriageMark triage_mark_for_action(TriageAction action);

class ContactSheetTriage {
 public:
  void set_rows(std::vector<TriageRow> rows);
  void clear_history();
  const std::vector<TriageRow>& rows() const { return rows_; }
  std::vector<TriageRow> visible_rows() const;
  std::vector<std::string> shot_ids() const;

  void set_show_hidden(bool on) { show_hidden_ = on; }
  bool show_hidden() const { return show_hidden_; }

  bool focus_id(const std::string& id);
  const std::string& focused_id() const { return focused_id_; }
  const TriageRow* focused_row() const;

  bool apply(TriageMark mark, const std::vector<std::string>& ids = {});
  bool apply_action(TriageAction action, const std::vector<std::string>& ids = {});
  bool undo();
  std::size_t undo_depth() const { return undo_.size(); }

  bool prev_shot();
  bool next_shot();

  TriageMark mark_of(const std::string& id) const;
  std::vector<std::pair<std::string, std::string>> hidden_ledger() const;
  bool restore_hidden(const std::string& id);

  // Bridge is registration-only: keep the frame for alignment, drop composite pixels.
  static bool registration_role(TriageMark mark);
  static bool composite_role(TriageMark mark);

 private:
  TriageRow* find(const std::string& id);
  const TriageRow* find(const std::string& id) const;
  void regroup();
  void push_undo(TriageUndo step);
  std::vector<std::string> target_ids(const std::vector<std::string>& ids) const;
  std::string shot_of(const std::string& id) const;

  std::vector<TriageRow> rows_;
  std::vector<TriageUndo> undo_;
  std::string focused_id_;
  bool show_hidden_ = false;
};

}  // namespace rp::dashboard
