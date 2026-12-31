#include "practice_drills_model.hpp"

namespace rp::dashboard::practice_drills {

namespace {

void fill_row(const json_lite::Value& row, DrillRow& out) {
  out.id = row.string_or("id");
  out.kind = row.string_or("kind");
  out.title = row.string_or("title");
  out.prompt = row.string_or("prompt");
  out.statement = row.string_or("statement");
  out.attempt_help = row.string_or("attempt_help");
  out.last_attempt = row.string_or("last_attempt");
  out.last_verdict = row.string_or("last_verdict");
}

}  // namespace

bool parse_drill_list(const json_lite::Value& root, DrillList& out) {
  if (!root.is_object()) return false;
  const auto* drills = root.find("drills");
  if (!drills || !drills->is_array()) return false;
  out = DrillList{};
  for (const auto& row : drills->arr_val) {
    if (!row.is_object()) return false;
    DrillRow item;
    fill_row(row, item);
    if (item.id.empty() || item.kind.empty()) return false;
    out.drills.push_back(std::move(item));
  }
  return true;
}

bool parse_drill(const json_lite::Value& root, DrillRow& out) {
  if (!root.is_object()) return false;
  out = DrillRow{};
  fill_row(root, out);
  return !out.id.empty() && !out.kind.empty();
}

bool parse_check_result(const json_lite::Value& root, CheckResult& out) {
  if (!root.is_object()) return false;
  out = CheckResult{};
  out.ok = root.bool_or("ok");
  out.rewritten = root.bool_or("rewritten");
  out.id = root.string_or("id");
  out.kind = root.string_or("kind");
  out.attempt = root.string_or("attempt");
  out.verdict = root.string_or("verdict");
  out.detail = root.string_or("detail");
  return !out.verdict.empty();
}

json_lite::Value build_submit_payload(const std::string& attempt) {
  return json_lite::Value::object({{"attempt", json_lite::Value::string(attempt)}});
}

}  // namespace rp::dashboard::practice_drills
