#include "stitch_lineage_model.hpp"

#include <string_view>

namespace rp::dashboard::stitch_lineage {

namespace {

std::string number_text(const json_lite::Value& row, std::string_view key) {
  const auto* v = row.find(key);
  if (!v || v->is_null()) return {};
  if (v->is_string()) return v->str_val;
  if (v->is_number()) {
    if (v->type == json_lite::Value::Type::Int) return std::to_string(v->int_val);
    return std::to_string(v->double_val);
  }
  return {};
}

}  // namespace

bool parse_store(const json_lite::Value& root, Store& out) {
  if (!root.is_object()) return false;
  out = Store{};
  out.notice = root.string_or("notice");
  out.output_path = root.string_or("output_path");
  out.history_path = root.string_or("history_path");
  out.lineage_path = root.string_or("lineage_path");
  out.history_error = root.string_or("history_error");
  out.lineage_error = root.string_or("lineage_error");
  out.lineage_verify_error = root.string_or("lineage_verify_error");
  out.wrote = root.bool_or("wrote", false);
  out.history_truncated = root.bool_or("history_truncated", false);
  if (const auto* verified = root.find("lineage_verified")) {
    if (verified->is_bool()) {
      out.has_lineage_verified = true;
      out.lineage_verified = verified->bool_val;
    }
  }
  if (const auto* missing = root.find("missing")) {
    if (missing->is_object()) {
      out.missing_output = missing->bool_or("output", false);
      out.missing_history = missing->bool_or("history", false);
      out.missing_lineage = missing->bool_or("lineage", false);
    }
  }
  if (const auto* outputs = root.find("outputs")) {
    if (!outputs->is_array()) return false;
    for (const auto& row : outputs->arr_val) {
      out.outputs.push_back({row.string_or("output_path"), row.string_or("lineage_path"),
                             row.string_or("name"), row.bool_or("output_missing", false)});
    }
  }
  if (const auto* history = root.find("history")) {
    if (!history->is_array()) return false;
    for (const auto& row : history->arr_val) {
      HistoryEvent event;
      event.edit_id = row.string_or("edit_id");
      event.kind = row.string_or("kind");
      event.time = row.string_or("time");
      event.reviewer = row.string_or("reviewer");
      event.reason = row.string_or("reason");
      event.status = row.string_or("status");
      event.resulting_digest = row.string_or("resulting_digest");
      event.seq = row.int_or("seq", 0);
      out.history.push_back(std::move(event));
    }
  }
  if (const auto* lineage = root.find("lineage")) {
    if (lineage->is_null()) {
      out.has_lineage = false;
    } else if (lineage->is_object()) {
      out.has_lineage = true;
      out.lineage.schema = lineage->string_or("schema");
      out.lineage.output_path = lineage->string_or("output_path");
      out.lineage.output_digest = lineage->string_or("output_digest");
      out.lineage.source_digest = lineage->string_or("source_digest");
      out.lineage.review_state = lineage->string_or("review_state");
      out.lineage.snapshot_id = lineage->string_or("snapshot_id");
      if (const auto* range = lineage->find("time_range")) {
        out.lineage.start_ms = number_text(*range, "start_ms");
        out.lineage.end_ms = number_text(*range, "end_ms");
      }
      if (const auto* settings = lineage->find("settings")) {
        out.lineage.settings = json_lite::dump(*settings);
      }
      if (const auto* frames = lineage->find("frames")) {
        if (!frames->is_array()) return false;
        for (const auto& row : frames->arr_val) {
          FrameRow frame;
          frame.path = row.string_or("path");
          frame.sha256 = row.string_or("sha256");
          frame.index = row.int_or("index", 0);
          frame.t_ms = number_text(row, "t_ms");
          out.lineage.frames.push_back(std::move(frame));
        }
      }
      if (const auto* ids = lineage->find("edit_ids")) {
        if (ids->is_array()) {
          for (const auto& row : ids->arr_val) {
            if (row.is_string()) out.lineage.edit_ids.push_back(row.str_val);
          }
        }
      }
    } else {
      return false;
    }
  }
  return true;
}

}  // namespace rp::dashboard::stitch_lineage
