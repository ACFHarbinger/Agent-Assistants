#include "hints_model.hpp"

namespace rp::dashboard::hints {

bool contains_patch(const std::string& text) {
  if (text.empty()) return false;
  const std::string padded = "\n" + text;
  const char* markers[] = {
      "diff --git", "\n--- ", "\n+++ ", "\n@@ ", "*** Begin Patch",
      "<<<<<<<", ">>>>>>>", "```diff",
  };
  for (const char* marker : markers) {
    if (text.find(marker) != std::string::npos) return true;
    if (padded.find(marker) != std::string::npos) return true;
  }
  return false;
}

bool parse_store(const json_lite::Value& root, Store& out) {
  if (!root.is_object()) return false;
  out = Store{};
  out.notice = root.string_or("notice");
  out.patched = root.bool_or("patched", false);
  out.rewritten = root.bool_or("rewritten", false);
  const auto* items = root.find("items");
  if (!items) return true;
  if (!items->is_array()) return false;
  for (const auto& row : items->arr_val) {
    Item item;
    item.id = row.string_or("id");
    item.title = row.string_or("title");
    item.marked_by = row.string_or("marked_by");
    item.attempt = row.string_or("attempt");
    item.status = row.string_or("status");
    item.hint_requested = row.bool_or("hint_requested", false);
    item.review_requested = row.bool_or("review_requested", false);
    item.hint_hidden = row.bool_or("hint_hidden", !item.hint_requested);
    if (item.hint_requested) item.hint = row.string_or("hint");
    if (item.review_requested) {
      if (const auto* review = row.find("review")) {
        item.review.summary = review->string_or("summary");
        item.review.patched = review->bool_or("patched", false);
        item.review.contains_patch = review->bool_or("contains_patch", false);
        if (const auto* findings = review->find("findings")) {
          if (!findings->is_array()) return false;
          for (const auto& finding : findings->arr_val) {
            item.review.findings.push_back(
                {finding.string_or("kind"), finding.string_or("detail")});
          }
        }
      }
    }
    out.items.push_back(std::move(item));
  }
  return true;
}

json_lite::Value build_mark_payload(const std::string& id, const std::string& title) {
  return json_lite::Value::object({
      {"id", json_lite::Value::string(id)},
      {"title", json_lite::Value::string(title)},
  });
}

json_lite::Value build_attempt_payload(const std::string& id, const std::string& attempt) {
  return json_lite::Value::object({
      {"id", json_lite::Value::string(id)},
      {"attempt", json_lite::Value::string(attempt)},
  });
}

json_lite::Value build_id_payload(const std::string& id) {
  return json_lite::Value::object({
      {"id", json_lite::Value::string(id)},
  });
}

}  // namespace rp::dashboard::hints
