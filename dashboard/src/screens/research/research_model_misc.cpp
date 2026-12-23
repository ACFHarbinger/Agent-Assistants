#include "research_model.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>
#include "core/json/json_lite.hpp"
#include "research_model_detail.hpp"




namespace rp::dashboard::research {
namespace jl = rp::dashboard::json_lite;

using namespace detail_research_model;


bool parse_t1_batch_preview(std::string_view json, T1BatchPreview& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error) || !root.is_object()) {
    if (error && error->empty()) *error = "T1 batch preview is not an object";
    return false;
  }
  out = T1BatchPreview{};
  out.shot = str_or_empty(root, "shot");
  out.file = str_or_empty(root, "file");
  out.seed = static_cast<int>(root.int_or("seed"));
  out.count = static_cast<int>(root.int_or("count"));
  out.already_checked = static_cast<int>(root.int_or("already_checked"));
  out.would_mark = static_cast<int>(root.int_or("would_mark"));
  if (out.shot.empty() || out.file.empty() || out.seed < 0 || out.count < 0 ||
      out.already_checked < 0 || out.would_mark < 0 ||
      out.already_checked + out.would_mark != out.count) {
    if (error) *error = "T1 batch preview counts do not add up";
    return false;
  }
  const auto* images = root.find("images");
  if (images && images->is_array()) {
    for (const auto& row : images->arr_val) {
      if (!row.is_object()) continue;
      T1BatchImage image;
      image.run = str_or_empty(row, "run");
      image.file = str_or_empty(row, "file");
      image.checked = row.bool_or("checked");
      if (!image.run.empty() && !image.file.empty()) out.images.push_back(std::move(image));
    }
  }
  if (static_cast<int>(out.images.size()) != out.count) {
    if (error) *error = "T1 batch preview image list does not match count";
    return false;
  }
  return true;
}

bool parse_t1_batch_result(std::string_view json, T1BatchResult& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error) || !root.is_object()) {
    if (error && error->empty()) *error = "T1 batch result is not an object";
    return false;
  }
  out = T1BatchResult{};
  out.batch_id = str_or_empty(root, "batch_id");
  out.shot = str_or_empty(root, "shot");
  out.file = str_or_empty(root, "file");
  out.seed = static_cast<int>(root.int_or("seed"));
  out.count = static_cast<int>(root.int_or("count"));
  out.already_checked = static_cast<int>(root.int_or("already_checked"));
  out.marked = static_cast<int>(root.int_or("marked"));
  if (out.shot.empty() || out.marked < 0) {
    if (error) *error = "T1 batch result is missing a shot or marked count";
    return false;
  }
  if (out.marked > 0 && out.batch_id.empty()) {
    if (error) *error = "T1 batch result marked images but has no batch id";
    return false;
  }
  return true;
}

bool parse_t1_batch_undo(std::string_view json, T1BatchUndo& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error) || !root.is_object()) {
    if (error && error->empty()) *error = "T1 batch undo is not an object";
    return false;
  }
  out = T1BatchUndo{};
  out.batch_id = str_or_empty(root, "batch_id");
  out.undone = root.bool_or("undone");
  out.restored = static_cast<int>(root.int_or("restored"));
  return !out.batch_id.empty() && out.undone && out.restored >= 0;
}

std::string t1_batch_preview_path(std::string_view shot, int seed) {
  return "/research/runs/t1-batch?shot=" + url_encode_component(shot) +
         "&seed=" + std::to_string(seed);
}

std::string t1_batch_summary(const T1BatchPreview& preview) {
  if (preview.count == 0) {
    return "No run has this shot and seed.";
  }
  if (preview.would_mark == 0) {
    return "All " + std::to_string(preview.count) + " images are already T1-checked.";
  }
  std::string text = "This will mark " + std::to_string(preview.would_mark) + " image";
  if (preview.would_mark != 1) text += "s";
  text += " T1-checked";
  if (preview.already_checked > 0) {
    text += " (" + std::to_string(preview.already_checked) + " already checked)";
  }
  text += ".";
  return text;
}

const char* delta_tone_token(DeltaTone tone) {
  switch (tone) {
    case DeltaTone::Positive: return "ok";
    case DeltaTone::Negative: return "error";
    case DeltaTone::Neutral:
    case DeltaTone::None: break;
  }
  return "";
}

const char* row_highlight_token(RowHighlight highlight) {
  switch (highlight) {
    case RowHighlight::Keep: return "ok";
    case RowHighlight::Candidate: return "warn";
    case RowHighlight::Locked: return "info";
    case RowHighlight::None: break;
  }
  return "";
}

const char* status_tone_token(StatusTone tone) {
  switch (tone) {
    case StatusTone::Active: return "ok";
    case StatusTone::Paused: return "warn";
    case StatusTone::Closed: return "muted";
    case StatusTone::Other: break;
  }
  return "info";
}

}  // namespace rp::dashboard::research
