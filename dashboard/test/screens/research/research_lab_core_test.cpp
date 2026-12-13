// Qt-free tests for the Research Lab tab model (Second-Mind lab port).

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "screens/research/research_lab_core.hpp"

#ifndef RP_RESEARCH_FIXTURE_DIR
#error "RP_RESEARCH_FIXTURE_DIR must point at dashboard/test/screens/research/fixtures"
#endif

using namespace rp::dashboard::research;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL: " << msg << "\n";
  }
}

std::string fixture(const std::string& name) {
  std::ifstream in(std::string(RP_RESEARCH_FIXTURE_DIR) + "/" + name, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  if (ss.str().empty()) {
    std::cerr << "missing fixture " << name << "\n";
    std::exit(2);
  }
  return ss.str();
}

void test_status() {
  LabStatus s;
  std::string err;
  check(parse_lab_status_json(fixture("lab_status.json"), s, &err), "parse status: " + err);
  check(s.checks.size() == 5, "five checks");
  check(s.checks[0].id == "vault" && s.checks[0].available, "vault available");
  check(s.checks[1].id == "python" && !s.checks[1].available, "python missing");
  check(s.checks[1].detail.find("PATH") != std::string::npos, "python detail");
  check(lab_missing_count(s) == 3, "three missing (python, wsmart_route, providers)");
  LabStatus bad;
  check(!parse_lab_status_json("{not json", bad), "bad JSON rejected");
  check(!parse_lab_status_json("{\"x\":1}", bad), "missing checks rejected");
}

void test_claims() {
  std::vector<LabClaimReport> reports;
  std::string err;
  check(parse_lab_claims_json(fixture("lab_claims.json"), reports, &err), "parse claims: " + err);
  check(reports.size() == 2, "two claims");
  check(reports[0].verdict == LabVerdict::Pass, "formalized passes");
  check(reports[0].record.faithfulness == "reviewed-statement", "hyphenated faithfulness");
  check(reports[0].record.axioms.size() == 3, "standard axioms");
  check(reports[1].verdict == LabVerdict::Fail, "overclaims fails");
  check(reports[1].findings.size() == 2, "two findings");
  check(reports[1].findings[1].code == "proved_prose", "proved_prose code");
  check(lab_failing_claims(reports) == 1, "one failing");
  check(std::string(lab_verdict_label(LabVerdict::Fail)) == "Fails the rules", "fail label");
  check(std::string(lab_verdict_hex(LabVerdict::Pass)) == "#1e7d4f", "pass colour");
}

void test_goals_and_proposals() {
  std::vector<LabGoal> goals;
  std::string err;
  check(parse_lab_goals_json(fixture("lab_goals.json"), goals, &err), "parse goals: " + err);
  check(goals.size() == 1 && goals[0].id.find("rosetta-knapsack") == 0, "goal id");
  check(goals[0].status == "active", "active");
  LabGoal one;
  check(parse_lab_goal_json("{\"goal\":{\"id\":\"g1\",\"title\":\"T\",\"body\":\"B\",\"status\":\"paused\"}}", one,
                            &err),
        "parse one goal: " + err);
  check(one.id == "g1" && one.status == "paused", "one goal fields");

  std::vector<LabProposal> proposals;
  check(parse_lab_proposals_json(fixture("lab_proposals.json"), proposals, &err),
        "parse proposals: " + err);
  check(proposals.size() == 2, "two proposals");
  check(proposals[0].learn_next.size() == 2 && proposals[0].learn_next[0] == "Mathlib Knapsack",
        "learn_next");
  check(proposals[0].confidence && std::fabs(*proposals[0].confidence - 0.4) < 1e-9, "confidence");
  check(proposals[1].source == "orchestrator" && proposals[1].task_id == "t-1", "orchestrator row");
}

void test_bodies() {
  std::string json, err;
  check(!lab_goal_create_body("", "x", json, &err), "empty title rejected");
  check(lab_goal_create_body("Rosetta", "line\n2", json, &err), "goal body");
  check(json.find("\"title\":\"Rosetta\"") != std::string::npos, "title field");
  check(json.find("\\n") != std::string::npos, "newline escaped");
  check(!lab_evidence_body("p", "proved", "r1", json, &err), "bad kind");
  check(lab_evidence_body("claims/a.md", "SUPPORTS", "run-1", json, &err), "evidence body");
  check(json.find("\"kind\":\"SUPPORTS\"") != std::string::npos, "kind field");
  check(json.find("claims/a.md") != std::string::npos, "path field");
}

}  // namespace

int main() {
  test_status();
  test_claims();
  test_goals_and_proposals();
  test_bodies();
  if (g_failures) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks ok\n";
  return 0;
}
