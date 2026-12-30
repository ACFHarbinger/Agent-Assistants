// Qt-free ctest for the Report screen core (#230) and Mutant Hunt (#647).

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"
#include "screens/report/report_model.hpp"

using namespace rp::dashboard::report;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  // ---- Existing Report core checks (#230) -----------------------------------
  const std::string metrics_body = R"({
    "telemetry": {"runs": 3, "wins": 2, "losses": 1, "win_rate": 0.6667, "events": 42, "source": "local"},
    "ledger": {"gross_cents": 1000, "cost_cents": 250, "net_cents": 750, "entries": 2},
    "markdown": "# Weekly\n...", "disclaimer": "advisory"
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(metrics_body, root), "parse metrics");
  Metrics m;
  expect(parse_metrics(root, m), "parse metrics struct");
  expect(m.telemetry.runs == 3 && m.ledger.net_cents == 750, "nested fields");
  expect(format_win_rate(m.telemetry.win_rate) == "66.7%", "rate format");
  expect(money(1000) == "$10.00", "money");
  expect(summarize_telemetry(m.telemetry).find("3 runs") == 0, "telemetry summary");
  expect(summarize_ledger(m.ledger).find("net $7.50") != std::string::npos, "ledger summary");

  const std::string check_body = R"({
    "ok": false,
    "workflows": [
      {"name": "card_art", "format": "rp-card@1", "issues": []},
      {"name": "boss_art", "format": "rp-boss@2", "issues": ["missing seed", "bad prompt"]}
    ]
  })";
  expect(rp::dashboard::json_lite::parse(check_body, root), "parse check");
  WorkflowCheck c;
  expect(parse_workflow_check(root, c), "parse check struct");
  expect(!c.ok && c.workflows.size() == 2, "workflow rows");
  expect(c.workflows[1].issues.size() == 2, "workflow issues");
  expect(!parse_workflow_check(Value::null(), c), "reject non-object");

  // ---- Mutant Hunt core checks (#647) ---------------------------------------
  const auto builtins = default_mutant_challenges();
  expect(builtins.size() >= 5, "at least 5 built-in surviving mutant challenges");
  for (const auto& ch : builtins) {
    expect(!ch.id.empty() && !ch.title.empty() && !ch.kind.empty(), "challenge metadata");
    expect(ch.runnable, "built-in challenge is runnable");
    expect(!ch.original_source.empty() && !ch.mutant_source.empty(), "both sources populated");
    expect(ch.original_source != ch.mutant_source, "mutant differs from original");
    expect(ch.unified_diff.find("@@") != std::string::npos, "unified diff has hunk header");
    expect(ch.unified_diff.find("\n-") != std::string::npos &&
               ch.unified_diff.find("\n+") != std::string::npos,
           "unified diff has - and + lines");
    const std::string stub = default_test_stub(ch);
    expect(stub.find("def test_mutant():") != std::string::npos, "neutral test stub");
    expect(stub.find("assert ") == std::string::npos, "zero generated assertions in stub");
  }

  expect(compute_unified_diff("a/x.py", "a\nb\n", "b/x.py", "a\nb\n").empty(),
         "identical sources yield empty diff");

  // Parse JSON array with mixed KILLED + SURVIVED + old/new substitution
  const std::string json_array = R"json([
    {
      "id": "m1",
      "name": "Clamp floor check",
      "kind": "boundary",
      "file": "sim/clamp.py",
      "function": "clamp_zero",
      "status": "KILLED",
      "original_source": "def clamp_zero(x):\n    return max(0, x)\n",
      "old": "max(0, x)",
      "new": "max(1, x)"
    },
    {
      "id": "m2",
      "name": "Strict positive check",
      "kind": "boundary",
      "file": "sim/positive.py",
      "function": "is_pos",
      "status": "SURVIVED",
      "original_source": "def is_pos(x):\n    return x > 0\n",
      "old": "return x > 0",
      "new": "return x >= 0"
    }
  ])json";
  std::vector<MutantChallenge> parsed;
  std::string err;
  expect(parse_mutant_report(json_array, parsed, &err), "parse JSON array");
  expect(parsed.size() == 1 && parsed[0].id == "m2", "filters out KILLED and keeps SURVIVED");
  expect(parsed[0].runnable && parsed[0].mutant_source.find("return x >= 0") != std::string::npos,
         "applies old->new replacement");
  expect(parsed[0].unified_diff.find("-    return x > 0") != std::string::npos,
         "computes unified diff");

  // Parse JSONL
  const std::string jsonl_body =
      R"({"id":"j1","status":"SURVIVED","file":"a.py","original_source":"def f(x):\n    return x + 1\n","mutant_source":"def f(x):\n    return x - 1\n"})"
      "\n"
      R"({"id":"j2","status":"KILLED","file":"b.py","original_source":"def g(x):\n    return x\n","mutant_source":"def g(x):\n    return 0\n"})"
      "\n";
  expect(parse_mutant_report(jsonl_body, parsed, &err), "parse JSONL");
  expect(parsed.size() == 1 && parsed[0].id == "j1", "JSONL survivor count");

  // Reject empty/invalid
  expect(!parse_mutant_report("   ", parsed, &err) && !err.empty(), "reject empty");
  expect(!parse_mutant_report("not json at all", parsed, &err), "reject garbage");

  // 3-way verdict classification
  const MutantRunOutcome pass_out{true, false, 0, "PASSED 1 test function(s)", ""};
  const MutantRunOutcome fail_out{true, false, 1, "", "AssertionError: expected False"};
  const MutantRunOutcome timeout_out{true, true, -1, "", "timeout"};
  const MutantRunOutcome not_started{false, false, -1, "", "exec error"};

  expect(evaluate_hunt_verdict(pass_out, fail_out) == HuntVerdict::Killed, "pass orig + fail mut = Killed");
  expect(evaluate_hunt_verdict(pass_out, timeout_out) == HuntVerdict::Killed, "pass orig + timeout mut = Killed");
  expect(evaluate_hunt_verdict(pass_out, pass_out) == HuntVerdict::Survived, "pass both = Survived");
  expect(evaluate_hunt_verdict(fail_out, fail_out) == HuntVerdict::BrokenTest, "fail orig = BrokenTest");
  expect(evaluate_hunt_verdict(fail_out, pass_out) == HuntVerdict::BrokenTest, "fail orig + pass mut = BrokenTest");
  expect(evaluate_hunt_verdict(not_started, pass_out) == HuntVerdict::BrokenTest, "not started orig = BrokenTest");

  // Session progress tracking
  MutantHuntSession session;
  expect(session.count() == static_cast<int>(builtins.size()), "session loads defaults");
  expect(session.progress().untested == session.count(), "all initially untested");
  expect(session.record_run(0, pass_out, pass_out) == HuntVerdict::Survived, "record survived");
  expect(session.record_run(1, fail_out, fail_out) == HuntVerdict::BrokenTest, "record broken");
  expect(session.record_run(0, pass_out, fail_out) == HuntVerdict::Killed, "record killed");
  const HuntProgress prog = session.progress();
  expect(prog.killed == 1 && prog.broken == 1 && prog.survived == 0 && prog.untested == session.count() - 2,
         "session progress counts");
  expect(prog.kill_rate > 0.19 && prog.kill_rate < 0.21, "kill rate 1/5");
  expect(session.summarize_progress().find("1 / 5 killed (20.0%)") != std::string::npos,
         "progress summary string");
  expect(session.state_at(0)->comparison_text.find("VERDICT: KILLED") != std::string::npos,
         "comparison text includes KILLED");
  expect(session.state_at(0)->comparison_text.find("=== Output / Traceback Diff ===") != std::string::npos,
         "comparison text includes output diff");

  session.reset_user_test_code(0);
  expect(session.state_at(0)->verdict == HuntVerdict::Untested, "reset restores Untested");

  std::cout << "report_core_test OK\n";
  return 0;
}
