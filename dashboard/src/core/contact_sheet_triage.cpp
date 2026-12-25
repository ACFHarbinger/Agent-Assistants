#include "core/contact_sheet_triage.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace rp::dashboard {
namespace {

std::string normalized_shot(const std::string& shot) {
  return shot.empty() ? std::string("ungrouped") : shot;
}

int upper_key(int key) {
  if (key >= 'a' && key <= 'z') return key - ('a' - 'A');
  return key;
}

}  // namespace

const char* triage_mark_label(TriageMark mark) {
  switch (mark) {
    case TriageMark::Keep:
      return "Keep";
    case TriageMark::Hide:
      return "Hide";
    case TriageMark::Uncertain:
      return "Uncertain";
    case TriageMark::Bridge:
      return "Bridge";
    case TriageMark::Unmarked:
      break;
  }
  return "";
}

TriageAction triage_action_for_key(int key, bool ctrl, bool shift) {
  const int k = upper_key(key);
  if (ctrl && k == kTriageKeyZ && !shift) return TriageAction::Undo;
  if (ctrl) return TriageAction::None;
  if (k == kTriageKeyZ && !shift) return TriageAction::Undo;
  if (shift && k == kTriageKeyH) return TriageAction::ToggleHidden;
  if (shift) return TriageAction::None;
  if (k == kTriageKeyK) return TriageAction::Keep;
  if (k == kTriageKeyH) return TriageAction::Hide;
  if (k == kTriageKeyU) return TriageAction::Uncertain;
  if (k == kTriageKeyB) return TriageAction::Bridge;
  if (key == kTriageKeyBracketLeft) return TriageAction::PrevShot;
  if (key == kTriageKeyBracketRight) return TriageAction::NextShot;
  return TriageAction::None;
}

TriageMark triage_mark_for_action(TriageAction action) {
  switch (action) {
    case TriageAction::Keep:
      return TriageMark::Keep;
    case TriageAction::Hide:
      return TriageMark::Hide;
    case TriageAction::Uncertain:
      return TriageMark::Uncertain;
    case TriageAction::Bridge:
      return TriageMark::Bridge;
    default:
      return TriageMark::Unmarked;
  }
}

void ContactSheetTriage::set_rows(std::vector<TriageRow> rows) {
  std::map<std::string, TriageMark> previous;
  for (const auto& row : rows_) previous[row.id] = row.mark;
  rows_ = std::move(rows);
  for (auto& row : rows_) {
    row.shot_id = normalized_shot(row.shot_id);
    const auto it = previous.find(row.id);
    if (it != previous.end() && row.mark == TriageMark::Unmarked) row.mark = it->second;
  }
  regroup();
  if (!focused_id_.empty() && find(focused_id_) == nullptr) focused_id_.clear();
  if (focused_id_.empty() && !rows_.empty()) focused_id_ = rows_.front().id;
}

void ContactSheetTriage::clear_history() { undo_.clear(); }

std::vector<TriageRow> ContactSheetTriage::visible_rows() const {
  std::vector<TriageRow> out;
  out.reserve(rows_.size());
  for (const auto& row : rows_) {
    if (!show_hidden_ && row.mark == TriageMark::Hide) continue;
    out.push_back(row);
  }
  return out;
}

std::vector<std::string> ContactSheetTriage::shot_ids() const {
  std::vector<std::string> out;
  for (const auto& row : rows_) {
    if (out.empty() || out.back() != row.shot_id) out.push_back(row.shot_id);
  }
  return out;
}

bool ContactSheetTriage::focus_id(const std::string& id) {
  if (find(id) == nullptr) return false;
  focused_id_ = id;
  return true;
}

const TriageRow* ContactSheetTriage::focused_row() const { return find(focused_id_); }

bool ContactSheetTriage::apply(TriageMark mark, const std::vector<std::string>& ids) {
  const auto targets = target_ids(ids);
  if (targets.empty()) return false;
  TriageUndo step;
  for (const auto& id : targets) {
    auto* row = find(id);
    if (row == nullptr || row->mark == mark) continue;
    step.changes.push_back({id, row->mark, mark});
    row->mark = mark;
  }
  if (step.changes.empty()) return false;
  push_undo(std::move(step));
  return true;
}

bool ContactSheetTriage::apply_action(TriageAction action, const std::vector<std::string>& ids) {
  switch (action) {
    case TriageAction::Keep:
    case TriageAction::Hide:
    case TriageAction::Uncertain:
    case TriageAction::Bridge:
      return apply(triage_mark_for_action(action), ids);
    case TriageAction::Undo:
      return undo();
    case TriageAction::PrevShot:
      return prev_shot();
    case TriageAction::NextShot:
      return next_shot();
    case TriageAction::ToggleHidden:
      show_hidden_ = !show_hidden_;
      return true;
    case TriageAction::None:
      break;
  }
  return false;
}

bool ContactSheetTriage::undo() {
  if (undo_.empty()) return false;
  const TriageUndo step = std::move(undo_.back());
  undo_.pop_back();
  for (const auto& change : step.changes) {
    if (auto* row = find(change.id)) row->mark = change.before;
  }
  return true;
}

bool ContactSheetTriage::prev_shot() {
  const auto shots = shot_ids();
  if (shots.empty()) return false;
  const std::string current = shot_of(focused_id_);
  auto it = std::find(shots.begin(), shots.end(), current);
  if (it == shots.end() || it == shots.begin()) return false;
  --it;
  for (const auto& row : visible_rows()) {
    if (row.shot_id == *it) return focus_id(row.id);
  }
  return false;
}

bool ContactSheetTriage::next_shot() {
  const auto shots = shot_ids();
  if (shots.empty()) return false;
  const std::string current = shot_of(focused_id_);
  auto it = std::find(shots.begin(), shots.end(), current);
  if (it == shots.end()) return false;
  ++it;
  if (it == shots.end()) return false;
  for (const auto& row : visible_rows()) {
    if (row.shot_id == *it) return focus_id(row.id);
  }
  return false;
}

TriageMark ContactSheetTriage::mark_of(const std::string& id) const {
  const auto* row = find(id);
  return row ? row->mark : TriageMark::Unmarked;
}

std::vector<std::pair<std::string, std::string>> ContactSheetTriage::hidden_ledger() const {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& row : rows_) {
    if (row.mark == TriageMark::Hide) out.emplace_back(row.id, "hide");
  }
  return out;
}

bool ContactSheetTriage::restore_hidden(const std::string& id) {
  const auto* row = find(id);
  if (row == nullptr || row->mark != TriageMark::Hide) return false;
  return apply(TriageMark::Keep, {id});
}

bool ContactSheetTriage::registration_role(TriageMark mark) {
  return mark != TriageMark::Hide;
}

bool ContactSheetTriage::composite_role(TriageMark mark) {
  return mark != TriageMark::Hide && mark != TriageMark::Bridge;
}

TriageRow* ContactSheetTriage::find(const std::string& id) {
  for (auto& row : rows_) {
    if (row.id == id) return &row;
  }
  return nullptr;
}

const TriageRow* ContactSheetTriage::find(const std::string& id) const {
  for (const auto& row : rows_) {
    if (row.id == id) return &row;
  }
  return nullptr;
}

void ContactSheetTriage::regroup() {
  std::vector<std::string> order;
  std::map<std::string, std::vector<TriageRow>> groups;
  for (auto& row : rows_) {
    if (groups[row.shot_id].empty()) order.push_back(row.shot_id);
    groups[row.shot_id].push_back(std::move(row));
  }
  rows_.clear();
  for (const auto& shot : order) {
    auto& group = groups[shot];
    rows_.insert(rows_.end(), group.begin(), group.end());
  }
}

void ContactSheetTriage::push_undo(TriageUndo step) {
  undo_.push_back(std::move(step));
  if (undo_.size() > kTriageUndoLimit) undo_.erase(undo_.begin());
}

std::vector<std::string> ContactSheetTriage::target_ids(const std::vector<std::string>& ids) const {
  if (!ids.empty()) return ids;
  if (!focused_id_.empty()) return {focused_id_};
  return {};
}

std::string ContactSheetTriage::shot_of(const std::string& id) const {
  const auto* row = find(id);
  return row ? row->shot_id : std::string();
}

}  // namespace rp::dashboard
