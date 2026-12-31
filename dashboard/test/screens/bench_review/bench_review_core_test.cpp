#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

#include "screens/bench_review/bench_review_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::bench_review;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  const std::string runs_json = R"({
    "root": "/tmp/runs",
    "metrics": ["composite_score", "dino_cos"],
    "runs": [{
      "name": "child_run", "mtime": 20, "base": "base_run", "agent": "grok",
      "n_images": 2, "n_sheets": 1, "sheets": ["sheet_1.png"],
      "dev": {"composite_score": 0.74, "dino_cos": 0.70},
      "eval": {"composite_score": 0.65}
    }]
  })";
  rp::dashboard::json_lite::Value root;
  expect(rp::dashboard::json_lite::parse(runs_json, root), "parse runs");
  RunList list;
  expect(parse_run_list(root, list), "run list");
  expect(list.runs.size() == 1 && list.runs[0].name == "child_run", "run name");
  expect(list.runs[0].n_sheets == 1 && list.runs[0].sheets[0] == "sheet_1.png", "sheets");
  expect(list.runs[0].dev.get("composite_score").value_or(0) > 0.73, "dev composite");

  const std::string trends_json = R"({
    "metric": "composite_score", "splits": ["dev", "eval"],
    "series": {
      "dev": [{"name": "a", "mtime": 1, "value": 0.70}, {"name": "b", "mtime": 2, "value": 0.74}],
      "eval": [{"name": "a", "mtime": 1, "value": 0.60}]
    }
  })";
  expect(rp::dashboard::json_lite::parse(trends_json, root), "parse trends");
  TrendSeries trends;
  expect(parse_trends(root, trends), "trends");
  expect(trends.dev.size() == 2 && trends.eval.size() == 1, "trend points");
  expect(trends.metric == "composite_score", "trend metric");

  const std::string deltas_json = R"({
    "run": "child_run", "base": "base_run",
    "splits": {
      "dev": [{"file": "dev1_cap_s101.png", "shot": "dev1_cap", "run": 0.70, "base": 0.60, "delta": 0.10}],
      "eval": []
    }
  })";
  expect(rp::dashboard::json_lite::parse(deltas_json, root), "parse deltas");
  DeltaTable deltas;
  expect(parse_deltas(root, deltas), "deltas");
  expect(deltas.dev.size() == 1 && deltas.dev[0].shot == "dev1_cap", "delta shot");
  expect(format_delta(deltas.dev[0].delta) == "+0.1000", "delta format");
  expect(format_delta(std::nullopt) == "—", "null delta");
  expect(format_score(std::nullopt) == "—", "null score");

  const std::string sheets_json = R"({"run": "child_run", "sheets": [{"file": "sheet_1.png", "bytes": 12, "content_type": "image/png"}]})";
  expect(rp::dashboard::json_lite::parse(sheets_json, root), "parse sheets");
  SheetList sheets;
  expect(parse_sheets(root, sheets) && sheets.sheets.size() == 1, "sheets");

  expect(!parse_run_list(rp::dashboard::json_lite::Value::array(), list), "reject non-object runs");

  // --- Bug-Spotting Drill tests ---
  const auto builtins = builtin_bug_spot_drills();
  expect(builtins.size() == 4, "4 builtin bug-spot drills");
  std::set<std::string> categories;
  for (const auto& d : builtins) {
    categories.insert(d.category);
    const auto lines = parse_unified_diff(d.unified_diff);
    expect(!lines.empty(), "parsed diff non-empty");
    expect(d.planted_line >= 1 && d.planted_line <= static_cast<int>(lines.size()),
           "planted_line in range");
    expect(d.hunk_start_line >= 1 && d.planted_line >= d.hunk_start_line &&
               d.planted_line <= d.hunk_end_line &&
               d.hunk_end_line <= static_cast<int>(lines.size()),
           "hunk bounds contain planted_line");
    expect(!d.explanation.empty(), "drill explanation present");
  }
  expect(categories.count("off-by-one") == 1, "has off-by-one");
  expect(categories.count("lifetime") == 1, "has lifetime");
  expect(categories.count("lock-ordering") == 1, "has lock-ordering");
  expect(categories.count("silent-fallback") == 1, "has silent-fallback");

  BugSpotSession session;
  // HARD HITL RULE: no reveal before lock.
  const auto& d0 = session.drills()[0];
  const auto pre_rev = session.reveal_for(d0.id);
  expect(!pre_rev.available && pre_rev.explanation.empty() && pre_rev.planted_line == 0 &&
             pre_rev.category.empty(),
         "no reveal before lock");

  // Empty / whitespace diagnosis or out-of-range line must be rejected.
  expect(!session.can_lock(d0.id, d0.planted_line, "   \t\n "), "cannot lock blank diagnosis");
  expect(!session.lock_attempt(d0.id, d0.planted_line, "   "), "reject blank diagnosis");
  expect(!session.lock_attempt(d0.id, 0, "line zero"), "reject line 0");
  expect(!session.lock_attempt(d0.id, 999, "line too high"), "reject out-of-range line");
  expect(!session.reveal_for(d0.id).available, "still locked after rejected attempt");

  // Exact hit
  expect(session.lock_attempt(d0.id, d0.planted_line, "Off-by-one clamp drops last frame"),
         "lock exact hit");
  expect(!session.lock_attempt(d0.id, d0.planted_line, "duplicate"), "cannot double-lock");
  const auto rev0 = session.reveal_for(d0.id);
  expect(rev0.available && rev0.outcome == LockOutcome::ExactLineHit, "exact hit reveal");
  expect(rev0.planted_line == d0.planted_line && !rev0.explanation.empty(), "revealed details");

  // Hunk hit on drill 1
  const auto& d1 = session.drills()[1];
  const int hunk_other = (d1.hunk_start_line != d1.planted_line) ? d1.hunk_start_line : d1.hunk_end_line;
  expect(session.lock_attempt(d1.id, hunk_other, "Dangling view to local string"), "lock hunk hit");
  expect(session.reveal_for(d1.id).outcome == LockOutcome::HunkHit, "hunk hit outcome");

  // Miss on drill 2
  const auto& d2 = session.drills()[2];
  expect(session.lock_attempt(d2.id, 2, "Check mutex order"), "lock miss");
  expect(session.reveal_for(d2.id).outcome == LockOutcome::Missed, "missed outcome");

  const DrillScore sc = session.score();
  expect(sc.attempts == 3 && sc.exact_hits == 1 && sc.hunk_hits == 1 && sc.total_hits() == 2,
         "score tally");

  // State round-trip
  const std::string saved_json = session.serialize_state();
  BugSpotSession restored;
  expect(restored.restore_state(saved_json), "restore drill state");
  const DrillScore rsc = restored.score();
  expect(rsc.attempts == 3 && rsc.exact_hits == 1 && rsc.hunk_hits == 1, "restored score");
  expect(restored.reveal_for(d0.id).available, "restored reveal available");

  // Reset attempt re-locks
  restored.reset_attempt(d0.id);
  expect(!restored.reveal_for(d0.id).available, "reset hides reveal");
  expect(restored.score().attempts == 2, "reset decrements attempts");

  // Custom JSON drill loading
  const std::string custom_json = R"({
    "drills": [{
      "id": "custom-1",
      "title": "Bounds check inversion",
      "file_path": "src/slice.cpp",
      "agent_name": "tester",
      "category": "off-by-one",
      "summary": "Check the upper bound check.",
      "unified_diff": [
        "@@ -1,3 +1,3 @@",
        "-if (idx >= n) return;",
        "+if (idx > n) return;"
      ],
      "planted_line": 3,
      "explanation": "Allowing idx == n reads one past the buffer."
    }]
  })";
  expect(rp::dashboard::json_lite::parse(custom_json, root), "parse custom drill JSON");
  std::vector<BugSpotDrill> parsed_custom;
  std::string err;
  expect(parse_bug_spot_drills(root, parsed_custom, err), "parse_bug_spot_drills valid");
  expect(parsed_custom.size() == 1 && parsed_custom[0].planted_line == 3, "custom drill line");

  const std::string bad_json = R"({"title": "Missing diff", "planted_line": 1, "explanation": "x"})";
  expect(rp::dashboard::json_lite::parse(bad_json, root), "parse bad drill JSON");
  expect(!parse_bug_spot_drills(root, parsed_custom, err), "reject drill missing diff");

  std::cout << "bench_review_core_test OK\n";
  return 0;
}
