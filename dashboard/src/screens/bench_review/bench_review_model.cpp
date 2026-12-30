#include "bench_review_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string_view>

namespace rp::dashboard::bench_review {

namespace {

std::optional<double> opt_number(const json_lite::Value& obj, std::string_view key) {
  const auto* v = obj.find(key);
  if (!v || !v->is_number()) return std::nullopt;
  return v->double_val;
}

ScoreMap parse_scores(const json_lite::Value* obj) {
  ScoreMap out;
  if (!obj || !obj->is_object()) return out;
  for (const auto& kv : obj->obj_val) {
    if (kv.second.is_number()) out.values.emplace_back(kv.first, kv.second.double_val);
  }
  return out;
}

std::vector<TrendPoint> parse_points(const json_lite::Value* arr) {
  std::vector<TrendPoint> out;
  if (!arr || !arr->is_array()) return out;
  for (const auto& item : arr->arr_val) {
    if (!item.is_object()) continue;
    TrendPoint p;
    p.name = item.string_or("name");
    p.mtime = item.opt_int("mtime");
    const auto value = opt_number(item, "value");
    if (!value || p.name.empty()) continue;
    p.value = *value;
    out.push_back(std::move(p));
  }
  return out;
}

std::vector<DeltaRow> parse_delta_rows(const json_lite::Value* arr) {
  std::vector<DeltaRow> out;
  if (!arr || !arr->is_array()) return out;
  for (const auto& item : arr->arr_val) {
    if (!item.is_object()) continue;
    DeltaRow row;
    row.file = item.string_or("file");
    row.shot = item.string_or("shot");
    row.run = opt_number(item, "run");
    row.base = opt_number(item, "base");
    row.delta = opt_number(item, "delta");
    if (!row.file.empty()) out.push_back(std::move(row));
  }
  return out;
}

std::string fmt6(double v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.4f", v);
  return buf;
}

std::string trim_copy(std::string_view sv) {
  size_t b = 0;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
  return std::string(sv.substr(b, e - b));
}

bool parse_hunk_new_start(std::string_view line, int& out_start) {
  // Parse "+<start>" from "@@ -a,b +c,d @@".
  const size_t plus = line.find('+');
  if (plus == std::string_view::npos) return false;
  size_t pos = plus + 1;
  if (pos >= line.size() || !std::isdigit(static_cast<unsigned char>(line[pos]))) return false;
  int val = 0;
  while (pos < line.size() && std::isdigit(static_cast<unsigned char>(line[pos]))) {
    val = val * 10 + (line[pos] - '0');
    ++pos;
  }
  out_start = val;
  return true;
}

std::string read_diff_field(const json_lite::Value& obj) {
  const auto* v = obj.find("unified_diff");
  if (!v) v = obj.find("diff");
  if (!v) return {};
  if (v->is_string()) return v->str_val;
  if (v->is_array()) {
    std::string out;
    for (size_t i = 0; i < v->arr_val.size(); ++i) {
      if (!v->arr_val[i].is_string()) continue;
      if (!out.empty()) out += '\n';
      out += v->arr_val[i].str_val;
    }
    return out;
  }
  return {};
}

bool parse_single_drill(const json_lite::Value& item, int index, BugSpotDrill& out, std::string& error) {
  if (!item.is_object()) {
    error = "Drill entry must be a JSON object";
    return false;
  }
  out = {};
  out.id = trim_copy(item.string_or("id"));
  out.title = trim_copy(item.string_or("title"));
  out.file_path = trim_copy(item.string_or("file_path"));
  if (out.file_path.empty()) out.file_path = trim_copy(item.string_or("file"));
  out.agent_name = trim_copy(item.string_or("agent_name"));
  if (out.agent_name.empty()) out.agent_name = trim_copy(item.string_or("agent", "agent"));
  out.category = trim_copy(item.string_or("category", "defect"));
  out.summary = trim_copy(item.string_or("summary"));
  out.unified_diff = read_diff_field(item);
  out.planted_line = static_cast<int>(item.int_or("planted_line"));
  out.hunk_start_line = static_cast<int>(item.int_or("hunk_start_line"));
  out.hunk_end_line = static_cast<int>(item.int_or("hunk_end_line"));
  out.explanation = trim_copy(item.string_or("explanation"));
  out.fix_hint = trim_copy(item.string_or("fix_hint"));

  if (out.id.empty()) out.id = "custom-drill-" + std::to_string(index + 1);
  if (out.title.empty()) {
    error = "Drill '" + out.id + "' is missing a title";
    return false;
  }
  const auto lines = parse_unified_diff(out.unified_diff);
  if (lines.empty()) {
    error = "Drill '" + out.id + "' has an empty unified_diff";
    return false;
  }
  if (out.planted_line < 1 || out.planted_line > static_cast<int>(lines.size())) {
    error = "Drill '" + out.id + "' has out-of-range planted_line";
    return false;
  }
  if (out.explanation.empty()) {
    error = "Drill '" + out.id + "' is missing an explanation";
    return false;
  }
  if (out.hunk_start_line <= 0 || out.hunk_end_line < out.hunk_start_line) {
    out.hunk_start_line = std::max(1, out.planted_line - 1);
    out.hunk_end_line = std::min(static_cast<int>(lines.size()), out.planted_line + 1);
  }
  return true;
}

std::string outcome_to_string(LockOutcome o) {
  switch (o) {
    case LockOutcome::ExactLineHit:
      return "exact";
    case LockOutcome::HunkHit:
      return "hunk";
    case LockOutcome::Missed:
      return "missed";
  }
  return "missed";
}

LockOutcome outcome_from_string(std::string_view s) {
  if (s == "exact") return LockOutcome::ExactLineHit;
  if (s == "hunk") return LockOutcome::HunkHit;
  return LockOutcome::Missed;
}

}  // namespace

std::optional<double> ScoreMap::get(std::string_view key) const {
  for (const auto& kv : values) {
    if (kv.first == key) return kv.second;
  }
  return std::nullopt;
}

bool parse_run_list(const json_lite::Value& root, RunList& out) {
  if (!root.is_object()) return false;
  out = {};
  out.root = root.string_or("root");
  if (const auto* metrics = root.find("metrics"); metrics && metrics->is_array()) {
    for (const auto& m : metrics->arr_val) {
      if (m.is_string()) out.metrics.push_back(m.str_val);
    }
  }
  const auto* runs = root.find("runs");
  if (!runs || !runs->is_array()) return false;
  for (const auto& item : runs->arr_val) {
    if (!item.is_object()) continue;
    RunRow row;
    row.name = item.string_or("name");
    if (row.name.empty()) continue;
    row.mtime = item.opt_int("mtime");
    row.base = item.string_or("base");
    row.agent = item.string_or("agent");
    row.n_images = static_cast<int>(item.int_or("n_images"));
    row.n_sheets = static_cast<int>(item.int_or("n_sheets"));
    if (const auto* sheets = item.find("sheets"); sheets && sheets->is_array()) {
      for (const auto& s : sheets->arr_val) {
        if (s.is_string()) row.sheets.push_back(s.str_val);
      }
    }
    row.dev = parse_scores(item.find("dev"));
    row.eval = parse_scores(item.find("eval"));
    out.runs.push_back(std::move(row));
  }
  return true;
}

bool parse_trends(const json_lite::Value& root, TrendSeries& out) {
  if (!root.is_object()) return false;
  out = {};
  out.metric = root.string_or("metric");
  if (const auto* splits = root.find("splits"); splits && splits->is_array()) {
    for (const auto& s : splits->arr_val) {
      if (s.is_string()) out.splits.push_back(s.str_val);
    }
  }
  const auto* series = root.find("series");
  if (!series || !series->is_object()) return false;
  out.dev = parse_points(series->find("dev"));
  out.eval = parse_points(series->find("eval"));
  return !out.metric.empty();
}

bool parse_deltas(const json_lite::Value& root, DeltaTable& out) {
  if (!root.is_object()) return false;
  out = {};
  out.run = root.string_or("run");
  out.base = root.string_or("base");
  const auto* splits = root.find("splits");
  if (!splits || !splits->is_object()) return false;
  out.dev = parse_delta_rows(splits->find("dev"));
  out.eval = parse_delta_rows(splits->find("eval"));
  return !out.run.empty() && !out.base.empty();
}

bool parse_sheets(const json_lite::Value& root, SheetList& out) {
  if (!root.is_object()) return false;
  out = {};
  out.run = root.string_or("run");
  const auto* sheets = root.find("sheets");
  if (!sheets || !sheets->is_array()) return false;
  for (const auto& item : sheets->arr_val) {
    if (!item.is_object()) continue;
    SheetItem row;
    row.file = item.string_or("file");
    row.bytes = item.int_or("bytes");
    row.content_type = item.string_or("content_type");
    if (!row.file.empty()) out.sheets.push_back(std::move(row));
  }
  return !out.run.empty();
}

std::string format_score(std::optional<double> value) {
  if (!value) return "—";
  return fmt6(*value);
}

std::string format_delta(std::optional<double> value) {
  if (!value) return "—";
  const double v = *value;
  if (std::fabs(v) < 5e-7) return "0.0000";
  return (v > 0 ? "+" : "−") + fmt6(std::fabs(v));
}

// ---------------------------------------------------------------------------
// Bug-Spotting Drill
// ---------------------------------------------------------------------------

std::vector<DiffLine> parse_unified_diff(std::string_view unified_diff) {
  std::vector<DiffLine> out;
  int line_no = 0;
  std::optional<int> new_line;
  size_t pos = 0;
  while (pos < unified_diff.size()) {
    size_t end = unified_diff.find('\n', pos);
    if (end == std::string_view::npos) end = unified_diff.size();
    std::string_view raw = unified_diff.substr(pos, end - pos);
    if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
    pos = end + (end < unified_diff.size() ? 1 : 0);

    DiffLine dl;
    dl.line_number = ++line_no;
    dl.text = std::string(raw);
    if (raw.rfind("@@", 0) == 0) {
      dl.kind = '@';
      int parsed_start = 0;
      if (parse_hunk_new_start(raw, parsed_start)) new_line = parsed_start;
      else new_line = std::nullopt;
    } else if (!raw.empty() && raw[0] == '+') {
      dl.kind = '+';
      if (new_line) {
        dl.new_line = *new_line;
        ++(*new_line);
      }
    } else if (!raw.empty() && raw[0] == '-') {
      dl.kind = '-';
    } else if (!raw.empty() && raw[0] == '\\') {
      dl.kind = '\\';
    } else {
      dl.kind = ' ';
      if (new_line) {
        dl.new_line = *new_line;
        ++(*new_line);
      }
    }
    out.push_back(std::move(dl));
  }
  return out;
}

std::vector<BugSpotDrill> builtin_bug_spot_drills() {
  return {
      BugSpotDrill{
          "drill-off-by-one-slice",
          "Frame window clamps one frame short",
          "pipeline/src/video/frame_window.cpp",
          "codex",
          "off-by-one",
          "Review this bounds-hardening edit to the preview clip frame-window collector.",
          "@@ -42,9 +42,10 @@ std::vector<int> collect_window_frames(const ClipIndex& clip,\n"
          "                                        int start_frame,\n"
          "                                        int count) {\n"
          "   std::vector<int> out;\n"
          "-  if (count <= 0 || start_frame < 0) return out;\n"
          "-  const int end = std::min(clip.total_frames, start_frame + count);\n"
          "+  if (count <= 0 || start_frame < 0 || start_frame >= clip.total_frames) {\n"
          "+    return out;\n"
          "+  }\n"
          "+  const int end = std::min(clip.total_frames - 1, start_frame + count);\n"
          "   out.reserve(static_cast<size_t>(end - start_frame));\n"
          "   for (int i = start_frame; i < end; ++i) {\n"
          "     out.push_back(clip.frame_ids[static_cast<size_t>(i)]);\n"
          "   }\n"
          "   return out;\n"
          " }",
          10,
          7,
          12,
          "Because the loop on line 12 uses a half-open bound (i < end), clamping end to "
          "clip.total_frames - 1 instead of clip.total_frames drops the final frame whenever "
          "start_frame + count reaches the end of the clip.",
          "Use std::min(clip.total_frames, start_frame + count) as the exclusive upper bound.",
      },
      BugSpotDrill{
          "drill-lifetime-dangling-ref",
          "Formatted preset label returns dangling view",
          "dashboard/src/core/preset_lookup.cpp",
          "grok",
          "lifetime",
          "Review this lookup update that appends the tier suffix to resolved preset labels.",
          "@@ -18,8 +18,10 @@ std::string_view resolve_preset_label(\n"
          "     const std::map<std::string, PresetEntry>& entries,\n"
          "     std::string_view raw_key) {\n"
          "   const std::string key = normalize_key(raw_key);\n"
          "   const auto it = entries.find(key);\n"
          "-  if (it == entries.end()) return \"default\";\n"
          "-  return it->second.label;\n"
          "+  if (it == entries.end()) return \"default\";\n"
          "+  const std::string formatted = it->second.label + \" (\" + it->second.tier + \")\";\n"
          "+  return std::string_view(formatted);\n"
          " }",
          10,
          8,
          10,
          "`formatted` is a local std::string destroyed on return. Returning a std::string_view "
          "bound to `formatted` leaves callers holding a dangling pointer (use-after-free).",
          "Return std::string by value or store the formatted label inside PresetEntry.",
      },
      BugSpotDrill{
          "drill-lock-ordering-queue",
          "Flush path inverts queue/cache mutex order",
          "host/src/job_queue_cache.cpp",
          "claude",
          "lock-ordering",
          "Review the new flush_completed() method added next to enqueue_job().",
          "@@ -54,10 +54,16 @@ void JobQueueCache::enqueue_job(JobSpec spec) {\n"
          "   std::lock_guard<std::mutex> qlock(queue_mu_);\n"
          "   std::lock_guard<std::mutex> clock(cache_mu_);\n"
          "   pending_.push_back(spec.id);\n"
          "   specs_[spec.id] = std::move(spec);\n"
          " }\n"
          "+\n"
          "+void JobQueueCache::flush_completed() {\n"
          "+  std::lock_guard<std::mutex> clock(cache_mu_);\n"
          "+  std::lock_guard<std::mutex> qlock(queue_mu_);\n"
          "+  for (auto it = specs_.begin(); it != specs_.end();) {\n"
          "+    if (it->second.done && !contains_id(pending_, it->first)) {\n"
          "+      it = specs_.erase(it);\n"
          "+    } else {\n"
          "+      ++it;\n"
          "+    }\n"
          "+  }\n"
          "+}",
          10,
          9,
          10,
          "enqueue_job() acquires queue_mu_ then cache_mu_, whereas flush_completed() acquires "
          "cache_mu_ then queue_mu_. Concurrent calls can deadlock via AB-BA lock-order inversion.",
          "Use std::scoped_lock lock(queue_mu_, cache_mu_) or acquire queue_mu_ before cache_mu_.",
      },
      BugSpotDrill{
          "drill-silent-fallback-manifest",
          "Manifest loader masks corrupt JSON with empty fallback",
          "pipeline/src/io/manifest_loader.py",
          "gemini",
          "silent-fallback",
          "Review this manifest loader change intended to handle optional manifest files.",
          "@@ -27,9 +27,12 @@ def load_manifest(path: Path) -> dict[str, Any]:\n"
          "     if not path.exists():\n"
          "         raise FileNotFoundError(f\"Missing manifest: {path}\")\n"
          "     raw = path.read_text(encoding=\"utf-8\")\n"
          "-    data = json.loads(raw)\n"
          "-    if not isinstance(data, dict):\n"
          "-        raise ValueError(\"Manifest root must be a JSON object\")\n"
          "-    return data\n"
          "+    try:\n"
          "+        data = json.loads(raw)\n"
          "+    except json.JSONDecodeError:\n"
          "+        return {\"items\": [], \"schema\": 1}\n"
          "+    if not isinstance(data, dict):\n"
          "+        return {\"items\": [], \"schema\": 1}\n"
          "+    return data",
          12,
          9,
          15,
          "Catching JSONDecodeError and non-dict roots to return an empty manifest silently "
          "swallows corrupt or truncated manifest files, causing downstream stages to behave as if "
          "zero items existed.",
          "Propagate JSONDecodeError and raise ValueError on non-object roots so corruption fails loudly.",
      },
  };
}

bool parse_bug_spot_drills(const json_lite::Value& root,
                           std::vector<BugSpotDrill>& out,
                           std::string& error) {
  out.clear();
  error.clear();
  if (root.is_array()) {
    for (size_t i = 0; i < root.arr_val.size(); ++i) {
      BugSpotDrill d;
      if (!parse_single_drill(root.arr_val[i], static_cast<int>(i), d, error)) return false;
      out.push_back(std::move(d));
    }
    if (out.empty()) {
      error = "Drill array is empty";
      return false;
    }
    return true;
  }
  if (root.is_object()) {
    if (const auto* drills = root.find("drills")) {
      if (!drills->is_array()) {
        error = "'drills' must be a JSON array";
        return false;
      }
      for (size_t i = 0; i < drills->arr_val.size(); ++i) {
        BugSpotDrill d;
        if (!parse_single_drill(drills->arr_val[i], static_cast<int>(i), d, error)) return false;
        out.push_back(std::move(d));
      }
      if (out.empty()) {
        error = "'drills' array is empty";
        return false;
      }
      return true;
    }
    BugSpotDrill single;
    if (!parse_single_drill(root, 0, single, error)) return false;
    out.push_back(std::move(single));
    return true;
  }
  error = "Expected a JSON object or array of drills";
  return false;
}

bool lock_drill_attempt(const BugSpotDrill& drill,
                        int suspect_line,
                        std::string_view diagnosis,
                        DrillAttempt& out_attempt) {
  const auto lines = parse_unified_diff(drill.unified_diff);
  const std::string clean_diag = trim_copy(diagnosis);
  if (lines.empty() || suspect_line < 1 || suspect_line > static_cast<int>(lines.size()) ||
      clean_diag.empty()) {
    return false;
  }
  out_attempt = {};
  out_attempt.drill_id = drill.id;
  out_attempt.suspect_line = suspect_line;
  out_attempt.diagnosis = clean_diag;
  out_attempt.locked = true;
  if (suspect_line == drill.planted_line) {
    out_attempt.outcome = LockOutcome::ExactLineHit;
  } else if (drill.hunk_start_line > 0 && suspect_line >= drill.hunk_start_line &&
             suspect_line <= drill.hunk_end_line) {
    out_attempt.outcome = LockOutcome::HunkHit;
  } else {
    out_attempt.outcome = LockOutcome::Missed;
  }
  return true;
}

DrillReveal reveal_after_lock(const BugSpotDrill& drill, const DrillAttempt& attempt) {
  DrillReveal rev;
  if (!attempt.locked || attempt.suspect_line <= 0 || trim_copy(attempt.diagnosis).empty() ||
      attempt.drill_id != drill.id) {
    return rev;
  }
  rev.available = true;
  rev.outcome = attempt.outcome;
  rev.planted_line = drill.planted_line;
  rev.hunk_start_line = drill.hunk_start_line;
  rev.hunk_end_line = drill.hunk_end_line;
  rev.category = drill.category;
  rev.explanation = drill.explanation;
  rev.fix_hint = drill.fix_hint;
  return rev;
}

BugSpotSession::BugSpotSession() : drills_(builtin_bug_spot_drills()) {}

void BugSpotSession::set_drills(std::vector<BugSpotDrill> drills) {
  drills_ = std::move(drills);
  attempts_.clear();
}

void BugSpotSession::append_drills(const std::vector<BugSpotDrill>& drills) {
  for (const auto& d : drills) {
    auto it = std::find_if(drills_.begin(), drills_.end(),
                           [&](const BugSpotDrill& existing) { return existing.id == d.id; });
    if (it != drills_.end()) {
      *it = d;
      attempts_.erase(d.id);
    } else {
      drills_.push_back(d);
    }
  }
}

const BugSpotDrill* BugSpotSession::find_drill(std::string_view drill_id) const {
  for (const auto& d : drills_) {
    if (d.id == drill_id) return &d;
  }
  return nullptr;
}

bool BugSpotSession::can_lock(std::string_view drill_id,
                              int suspect_line,
                              std::string_view diagnosis) const {
  const BugSpotDrill* drill = find_drill(drill_id);
  if (!drill) return false;
  if (auto it = attempts_.find(drill_id); it != attempts_.end() && it->second.locked) {
    return false;
  }
  const auto lines = parse_unified_diff(drill->unified_diff);
  return suspect_line >= 1 && suspect_line <= static_cast<int>(lines.size()) &&
         !trim_copy(diagnosis).empty();
}

bool BugSpotSession::lock_attempt(std::string_view drill_id,
                                  int suspect_line,
                                  std::string_view diagnosis) {
  const BugSpotDrill* drill = find_drill(drill_id);
  if (!drill) return false;
  if (auto it = attempts_.find(drill_id); it != attempts_.end() && it->second.locked) {
    return false;
  }
  DrillAttempt attempt;
  if (!lock_drill_attempt(*drill, suspect_line, diagnosis, attempt)) return false;
  attempts_[drill->id] = std::move(attempt);
  return true;
}

void BugSpotSession::reset_attempt(std::string_view drill_id) {
  auto it = attempts_.find(drill_id);
  if (it != attempts_.end()) attempts_.erase(it);
}

std::optional<DrillAttempt> BugSpotSession::attempt_for(std::string_view drill_id) const {
  auto it = attempts_.find(drill_id);
  if (it == attempts_.end()) return std::nullopt;
  return it->second;
}

DrillReveal BugSpotSession::reveal_for(std::string_view drill_id) const {
  const BugSpotDrill* drill = find_drill(drill_id);
  auto it = attempts_.find(drill_id);
  if (!drill || it == attempts_.end()) return DrillReveal{};
  return reveal_after_lock(*drill, it->second);
}

DrillScore BugSpotSession::score() const {
  DrillScore s;
  for (const auto& [id, attempt] : attempts_) {
    (void)id;
    if (!attempt.locked) continue;
    ++s.attempts;
    if (attempt.outcome == LockOutcome::ExactLineHit) ++s.exact_hits;
    else if (attempt.outcome == LockOutcome::HunkHit) ++s.hunk_hits;
  }
  return s;
}

std::string BugSpotSession::serialize_state() const {
  using json_lite::Value;
  std::vector<Value> arr;
  for (const auto& [id, attempt] : attempts_) {
    if (!attempt.locked) continue;
    arr.push_back(Value::object({
        {"drill_id", Value::string(id)},
        {"suspect_line", Value::integer(attempt.suspect_line)},
        {"diagnosis", Value::string(attempt.diagnosis)},
        {"locked", Value::boolean(true)},
        {"outcome", Value::string(outcome_to_string(attempt.outcome))},
    }));
  }
  return json_lite::dump(Value::object({{"attempts", Value::array(std::move(arr))}}));
}

bool BugSpotSession::restore_state(std::string_view json_text) {
  json_lite::Value root;
  if (!json_lite::parse(std::string(json_text), root) || !root.is_object()) return false;
  const auto* arr = root.find("attempts");
  if (!arr || !arr->is_array()) return false;
  std::map<std::string, DrillAttempt, std::less<>> restored;
  for (const auto& item : arr->arr_val) {
    if (!item.is_object()) continue;
    DrillAttempt a;
    a.drill_id = trim_copy(item.string_or("drill_id"));
    a.suspect_line = static_cast<int>(item.int_or("suspect_line"));
    a.diagnosis = trim_copy(item.string_or("diagnosis"));
    a.locked = item.bool_or("locked", false);
    if (!a.locked || a.drill_id.empty() || a.suspect_line <= 0 || a.diagnosis.empty()) continue;
    if (const BugSpotDrill* drill = find_drill(a.drill_id)) {
      DrillAttempt validated;
      if (lock_drill_attempt(*drill, a.suspect_line, a.diagnosis, validated)) {
        restored[a.drill_id] = std::move(validated);
      }
    } else {
      a.outcome = outcome_from_string(item.string_or("outcome"));
      restored[a.drill_id] = std::move(a);
    }
  }
  attempts_ = std::move(restored);
  return true;
}

}  // namespace rp::dashboard::bench_review
