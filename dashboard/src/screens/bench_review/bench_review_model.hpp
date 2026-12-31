#pragma once

// Qt-free core for the Bench Review screen:
//  - parse GET /bench-review JSON (runs, trends, deltas, sheets)
//  - Bug-Spotting Drill model, unified diff parser, JSON fixture loader,
//    and strict HITL attempt/reveal/score state.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::bench_review {

struct ScoreMap {
  std::vector<std::pair<std::string, double>> values;
  std::optional<double> get(std::string_view key) const;
};

struct RunRow {
  std::string name;
  std::optional<int64_t> mtime;
  std::string base;
  std::string agent;
  int n_images = 0;
  int n_sheets = 0;
  std::vector<std::string> sheets;
  ScoreMap dev;
  ScoreMap eval;
};

struct RunList {
  std::string root;
  std::vector<std::string> metrics;
  std::vector<RunRow> runs;
};

struct TrendPoint {
  std::string name;
  std::optional<int64_t> mtime;
  double value = 0.0;
};

struct TrendSeries {
  std::string metric;
  std::vector<std::string> splits;
  std::vector<TrendPoint> dev;
  std::vector<TrendPoint> eval;
};

struct DeltaRow {
  std::string file;
  std::string shot;
  std::optional<double> run;
  std::optional<double> base;
  std::optional<double> delta;
};

struct DeltaTable {
  std::string run;
  std::string base;
  std::vector<DeltaRow> dev;
  std::vector<DeltaRow> eval;
};

struct SheetItem {
  std::string file;
  int64_t bytes = 0;
  std::string content_type;
};

struct SheetList {
  std::string run;
  std::vector<SheetItem> sheets;
};

bool parse_run_list(const json_lite::Value& root, RunList& out);
bool parse_trends(const json_lite::Value& root, TrendSeries& out);
bool parse_deltas(const json_lite::Value& root, DeltaTable& out);
bool parse_sheets(const json_lite::Value& root, SheetList& out);

std::string format_score(std::optional<double> value);
std::string format_delta(std::optional<double> value);

// ---------------------------------------------------------------------------
// Bug-Spotting Drill (HITL-DASH)
// ---------------------------------------------------------------------------

struct DiffLine {
  int line_number = 0;           // 1-based line number in the unified diff
  std::optional<int> new_line;   // 1-based new-file line number for '+' and ' ' lines
  char kind = ' ';               // '@', '+', '-', ' ', or '\\'
  std::string text;
};

struct BugSpotDrill {
  std::string id;
  std::string title;
  std::string file_path;
  std::string agent_name;
  std::string category;        // Hidden until attempt is locked
  std::string summary;         // Neutral context shown before attempt
  std::string unified_diff;
  int planted_line = 0;        // 1-based diff line number (hidden until lock)
  int hunk_start_line = 0;     // Inclusive 1-based diff line range (hidden until lock)
  int hunk_end_line = 0;
  std::string explanation;     // Hidden until attempt is locked
  std::string fix_hint;        // Hidden until attempt is locked
};

enum class LockOutcome {
  ExactLineHit,
  HunkHit,
  Missed,
};

struct DrillAttempt {
  std::string drill_id;
  int suspect_line = 0;
  std::string diagnosis;
  bool locked = false;
  LockOutcome outcome = LockOutcome::Missed;
};

struct DrillReveal {
  bool available = false;  // Strictly false until a non-empty attempt is locked
  LockOutcome outcome = LockOutcome::Missed;
  int planted_line = 0;
  int hunk_start_line = 0;
  int hunk_end_line = 0;
  std::string category;
  std::string explanation;
  std::string fix_hint;
};

struct DrillScore {
  int attempts = 0;
  int exact_hits = 0;
  int hunk_hits = 0;
  int total_hits() const { return exact_hits + hunk_hits; }
};

std::vector<DiffLine> parse_unified_diff(std::string_view unified_diff);
std::vector<BugSpotDrill> builtin_bug_spot_drills();
bool parse_bug_spot_drills(const json_lite::Value& root,
                           std::vector<BugSpotDrill>& out,
                           std::string& error);

bool lock_drill_attempt(const BugSpotDrill& drill,
                        int suspect_line,
                        std::string_view diagnosis,
                        DrillAttempt& out_attempt);

DrillReveal reveal_after_lock(const BugSpotDrill& drill, const DrillAttempt& attempt);

class BugSpotSession {
 public:
  BugSpotSession();

  void set_drills(std::vector<BugSpotDrill> drills);
  void append_drills(const std::vector<BugSpotDrill>& drills);
  const std::vector<BugSpotDrill>& drills() const { return drills_; }
  const BugSpotDrill* find_drill(std::string_view drill_id) const;

  bool can_lock(std::string_view drill_id, int suspect_line, std::string_view diagnosis) const;
  bool lock_attempt(std::string_view drill_id, int suspect_line, std::string_view diagnosis);
  void reset_attempt(std::string_view drill_id);

  std::optional<DrillAttempt> attempt_for(std::string_view drill_id) const;
  DrillReveal reveal_for(std::string_view drill_id) const;
  DrillScore score() const;

  std::string serialize_state() const;
  bool restore_state(std::string_view json_text);

 private:
  std::vector<BugSpotDrill> drills_;
  std::map<std::string, DrillAttempt, std::less<>> attempts_;
};

}  // namespace rp::dashboard::bench_review
