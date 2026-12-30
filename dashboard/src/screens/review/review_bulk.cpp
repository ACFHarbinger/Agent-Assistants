// Qt-free bulk-review helpers for M-UX-07 (#541). See review_model.hpp.
#include "review_model.hpp"

#include <sstream>

namespace rp::dashboard::review {

PinnedSelection pin_selection(const std::vector<std::string>& keys, const std::vector<GridItem>& items,
                              const VerdictIndex& verdicts) {
  PinnedSelection pinned;
  for (const std::string& key : keys) {
    const GridItem* found = nullptr;
    for (const GridItem& item : items) {
      if (item_key(item) == key) {
        found = &item;
        break;
      }
    }
    if (!found || is_pack_root(found->library)) continue;
    PinnedMember member;
    member.item = *found;
    if (const Verdict* prior = verdict_of(*found, verdicts)) member.prior = *prior;
    pinned.members.push_back(std::move(member));
  }
  return pinned;
}

BulkPreview preview_bulk(const PinnedSelection& pinned, const std::vector<GridItem>& filtered) {
  BulkPreview preview;
  preview.count = static_cast<int>(pinned.members.size());
  for (const PinnedMember& member : pinned.members) {
    const std::string key = item_key(member.item);
    bool visible = false;
    for (const GridItem& item : filtered) {
      if (item_key(item) == key) {
        visible = true;
        break;
      }
    }
    if (!visible) {
      preview.hidden_keys.push_back(key);
      preview.hidden_names.push_back(member.item.name.empty() ? member.item.rel : member.item.name);
    }
  }
  return preview;
}

std::string format_bulk_preview(const std::string& verdict, const BulkPreview& preview) {
  std::ostringstream out;
  out << "Bulk " << verdict << " will apply to " << preview.count << " selected item"
      << (preview.count == 1 ? "" : "s");
  if (!preview.hidden_names.empty()) {
    out << ", including " << preview.hidden_names.size() << " hidden by the current filter: ";
    for (std::size_t i = 0; i < preview.hidden_names.size(); ++i) {
      if (i) out << ", ";
      out << preview.hidden_names[i];
    }
  }
  out << ". Confirm to write.";
  return out.str();
}

BulkOutcome classify_write(int status, bool timed_out) {
  if (timed_out || status == 0 || status >= 500) return BulkOutcome::Unknown;
  if (status >= 200 && status < 300) return BulkOutcome::Confirmed;
  return BulkOutcome::Rejected;
}

std::string format_bulk_results(const std::vector<BulkItemResult>& results) {
  std::vector<std::string> confirmed;
  std::vector<std::string> rejected;
  std::vector<std::string> unknown;
  for (const BulkItemResult& row : results) {
    const std::string label = row.name.empty() ? row.key : row.name;
    if (row.outcome == BulkOutcome::Confirmed) confirmed.push_back(label);
    else if (row.outcome == BulkOutcome::Rejected) rejected.push_back(label);
    else unknown.push_back(label);
  }
  auto join = [](const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (i) out += ", ";
      out += names[i];
    }
    return out.empty() ? std::string("none") : out;
  };
  std::ostringstream text;
  text << "Confirmed: " << join(confirmed) << ". Rejected: " << join(rejected)
       << ". Unknown: " << join(unknown) << ".";
  return text.str();
}

std::string bulk_item_op_id(const std::string& bulk_id, const std::string& item_key) {
  return bulk_id + ":" + item_key;
}

std::string bulk_undo_op_id(const std::string& bulk_id, const std::string& item_key) {
  return bulk_id + ":undo:" + item_key;
}

BulkOutcome classify_reread(const std::optional<Verdict>& current, const std::optional<Verdict>& prior,
                            const std::string& intended_verdict, const std::string& intended_op_id) {
  if (current.has_value()) {
    if (!intended_op_id.empty() && current->op_id == intended_op_id) return BulkOutcome::Confirmed;
    if (current->verdict == intended_verdict && intended_op_id.empty()) return BulkOutcome::Confirmed;
  }
  const bool current_empty = !current.has_value() || current->cleared;
  const bool prior_empty = !prior.has_value() || prior->cleared;
  if (current_empty && prior_empty) return BulkOutcome::Unknown;
  if (current.has_value() && prior.has_value() && current->verdict == prior->verdict &&
      current->note == prior->note && current->ts == prior->ts)
    return BulkOutcome::Unknown;
  return BulkOutcome::Rejected;
}

std::string format_undo_results(const std::vector<UndoItemResult>& results) {
  std::vector<std::string> restored;
  std::vector<std::string> conflicts;
  std::vector<std::string> unknown;
  for (const UndoItemResult& row : results) {
    const std::string label = row.name.empty() ? row.key : row.name;
    if (row.conflict) conflicts.push_back(label);
    else if (row.restored) restored.push_back(label);
    else unknown.push_back(label);
  }
  auto join = [](const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (i) out += ", ";
      out += names[i];
    }
    return out.empty() ? std::string("none") : out;
  };
  std::ostringstream text;
  text << "Undo restored: " << join(restored) << ". Conflict: " << join(conflicts)
       << ". Unknown: " << join(unknown) << ".";
  return text.str();
}

}  // namespace rp::dashboard::review
