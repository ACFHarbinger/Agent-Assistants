#pragma once

// Qt-free model for the Research screen's Lab tab: Second-Mind Research Lab
// (claims, environment probes, goal-directed proposals) as served by
// GET/POST /ca/lab/.... Pure C++17 so ctest covers parsing without Qt.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard::research {

struct LabCheck {
  std::string id;
  std::string label;
  bool available = false;
  std::string detail;
  std::string needed_for;
};

struct LabStatus {
  std::vector<LabCheck> checks;
};

enum class LabVerdict { Pass, Warn, Fail, Unknown };

struct LabEvidence {
  std::string kind;  // SUPPORTS | REFUTES
  std::string run;
};

struct LabClaimRecord {
  std::string empirical;
  std::string formal;
  std::string faithfulness;
  std::string review;
  std::string lean_declaration;
  std::vector<std::string> axioms;
  std::string axioms_source;
  bool axiom_extension_reviewed = false;
  std::string reviewed_source;
  std::vector<LabEvidence> evidence;
};

struct LabFinding {
  std::string code;
  std::string severity;  // warning | error
  std::string message;
};

struct LabClaimReport {
  std::string id;
  std::string title;
  std::string path;
  LabVerdict verdict = LabVerdict::Unknown;
  LabClaimRecord record;
  std::vector<LabFinding> findings;
};

struct LabGoal {
  std::string id;
  std::string title;
  std::string body;
  std::string created_at;
  std::string updated_at;
  std::string status;
};

struct LabProposal {
  std::string id;
  std::string goal_id;
  std::string title;
  std::string rationale;
  std::vector<std::string> learn_next;
  std::vector<std::string> related_claims;
  std::optional<double> confidence;
  std::string agent;
  std::string created_at;
  std::string task_id;
  std::string source;
};

struct LabImportedRun {
  std::string run_id;
  std::string kind;
  std::string problem;
  std::string graph_id;
  std::optional<int64_t> seed;
  std::optional<bool> feasible;
  bool exploration_mode = false;
  bool golden_eligible = true;
  std::string manifest_sha256;
  std::string metrics_sha256;
  std::string producing_revision;
  std::string experiment_note;
  size_t artifact_count = 0;
  std::string imported_at;
};

LabVerdict parse_lab_verdict(std::string_view text);
const char* lab_verdict_label(LabVerdict v);
const char* lab_verdict_token(LabVerdict v);  // theme token; "" for Unknown

bool parse_lab_status_json(std::string_view json, LabStatus& out, std::string* error = nullptr);
bool parse_lab_claims_json(std::string_view json, std::vector<LabClaimReport>& out,
                           std::string* error = nullptr);
bool parse_lab_goals_json(std::string_view json, std::vector<LabGoal>& out, std::string* error = nullptr);
bool parse_lab_goal_json(std::string_view json, LabGoal& out, std::string* error = nullptr);
bool parse_lab_proposals_json(std::string_view json, std::vector<LabProposal>& out,
                              std::string* error = nullptr);
bool parse_lab_runs_json(std::string_view json, std::vector<LabImportedRun>& out,
                         std::string* error = nullptr);
bool parse_lab_run_import_json(std::string_view json, LabImportedRun& out,
                               std::string* error = nullptr);

// POST /ca/lab/goals body. Empty title is invalid.
bool lab_goal_create_body(std::string_view title, std::string_view body, std::string& json_out,
                          std::string* error = nullptr);
// POST /ca/lab/claims/evidence body.
bool lab_evidence_body(std::string_view path, std::string_view kind, std::string_view run,
                       std::string& json_out, std::string* error = nullptr);
// POST /ca/lab/runs/import body. Empty path is invalid.
bool lab_run_import_body(std::string_view path, std::string& json_out,
                         std::string* error = nullptr);

int lab_missing_count(const LabStatus& status);
int lab_failing_claims(const std::vector<LabClaimReport>& reports);

}  // namespace rp::dashboard::research
