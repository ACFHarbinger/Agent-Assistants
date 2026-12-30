#pragma once

// Qt-free core for the native Report screen (#230) and Mutant Hunt (#647):
// GET /metrics and GET /workflows/check parsing, money/win-rate formatters,
// surviving-mutant JSON/JSONL parsing, unified diff generation, and
// human-written test verdict tracking (KILLED / SURVIVED / BROKEN TEST).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::report {

struct Telemetry {
  int64_t runs = 0;
  int64_t wins = 0;
  int64_t losses = 0;
  std::optional<double> win_rate;
  int64_t events = 0;
  std::string source;
};

struct LedgerSummary {
  int64_t gross_cents = 0;
  int64_t cost_cents = 0;
  int64_t net_cents = 0;
  int64_t entries = 0;
};

struct Metrics {
  Telemetry telemetry;
  LedgerSummary ledger;
  std::string markdown;
  std::string disclaimer;
};

struct WorkflowItem {
  std::string name;
  std::string format;
  std::vector<std::string> issues;
};

struct WorkflowCheck {
  bool ok = false;
  std::vector<WorkflowItem> workflows;
};

bool parse_metrics(const json_lite::Value& root, Metrics& out);
bool parse_workflow_check(const json_lite::Value& root, WorkflowCheck& out);

std::string money(int64_t cents);
std::string format_win_rate(const std::optional<double>& rate);

// One summary line: "3 runs · 2 wins · 1 losses · 66.7% · 12 events · source local".
std::string summarize_telemetry(const Telemetry& t);

// One summary line: "Gross $10.00 · cost $2.00 · net $8.00 · 4 ledger entries".
std::string summarize_ledger(const LedgerSummary& l);

// ---- Mutant Hunt (#647) -----------------------------------------------------

enum class HuntVerdict {
  Untested,
  Killed,
  Survived,
  BrokenTest,
};

std::string hunt_verdict_label(HuntVerdict verdict);
std::string hunt_verdict_tone(HuntVerdict verdict);

struct MutantChallenge {
  std::string id;
  std::string title;
  std::string kind;
  std::string file_path;
  std::string module_name;
  std::string function_name;
  int line_number = 1;
  std::string original_source;
  std::string mutant_source;
  std::string unified_diff;
  std::string status = "SURVIVED";
  bool runnable = true;
};

struct MutantRunOutcome {
  bool started = false;
  bool timed_out = false;
  int exit_code = -1;
  std::string stdout_text;
  std::string stderr_text;
};

struct MutantState {
  std::string user_test_code;
  HuntVerdict verdict = HuntVerdict::Untested;
  std::string original_log;
  std::string mutant_log;
  std::string comparison_text;
  int attempts = 0;
};

struct HuntProgress {
  int total = 0;
  int killed = 0;
  int survived = 0;
  int broken = 0;
  int untested = 0;
  double kill_rate = 0.0;
};

// Standard unified diff between left_text and right_text with context_lines context.
std::string compute_unified_diff(const std::string& left_label,
                                 const std::string& left_text,
                                 const std::string& right_label,
                                 const std::string& right_text,
                                 int context_lines = 3);

// Built-in self-contained Python surviving-mutant challenges (boundary, flipped
// operator, missing guard, altered constant, off-by-one). Zero hints or generated tests.
std::vector<MutantChallenge> default_mutant_challenges();

// Neutral empty `def test_mutant():` stub with zero generated assertions or hints.
std::string default_test_stub(const MutantChallenge& challenge);

// Parse surviving-mutant JSON (array, object with mutants/survivors/results/rows,
// or JSONL). Non-surviving records (status != SURVIVED) are filtered out.
bool parse_mutant_report(const std::string& raw_text,
                         std::vector<MutantChallenge>& out,
                         std::string* error = nullptr);

// Verdict rules:
// - Fails/times out/not started on original -> BrokenTest
// - Passes on original and fails/times out on mutant -> Killed
// - Passes on both -> Survived
HuntVerdict evaluate_hunt_verdict(const MutantRunOutcome& original,
                                  const MutantRunOutcome& mutant);

std::string format_run_log(const MutantRunOutcome& outcome);

std::string format_run_comparison(const MutantRunOutcome& original,
                                  const MutantRunOutcome& mutant,
                                  HuntVerdict verdict);

class MutantHuntSession {
 public:
  MutantHuntSession();

  void load_challenges(std::vector<MutantChallenge> challenges);
  void load_defaults();

  int count() const { return static_cast<int>(challenges_.size()); }
  bool empty() const { return challenges_.empty(); }

  int selected_index() const { return selected_index_; }
  void select(int index);

  const MutantChallenge* challenge_at(int index) const;
  const MutantState* state_at(int index) const;

  void set_user_test_code(int index, std::string code);
  void reset_user_test_code(int index);

  HuntVerdict record_run(int index,
                         const MutantRunOutcome& original,
                         const MutantRunOutcome& mutant);

  HuntProgress progress() const;
  std::string summarize_progress() const;

 private:
  std::vector<MutantChallenge> challenges_;
  std::vector<MutantState> states_;
  int selected_index_ = -1;
};

}  // namespace rp::dashboard::report
