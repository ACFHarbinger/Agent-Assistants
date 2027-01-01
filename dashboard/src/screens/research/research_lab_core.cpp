#include "research_lab_core.hpp"

#include <cstdio>
#include <utility>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::research {

namespace jl = rp::dashboard::json_lite;

namespace {

std::string str_or(const jl::Value& obj, std::string_view key) {
  return obj.string_or(key, "");
}

std::vector<std::string> string_array(const jl::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->arr_val) {
    if (item.is_string()) out.push_back(item.str_val);
  }
  return out;
}

bool parse_root_object(std::string_view json, jl::Value& root, std::string* error) {
  if (!jl::parse(json, root) || !root.is_object()) {
    if (error) *error = "invalid JSON";
    return false;
  }
  return true;
}

std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  return out;
}

LabClaimRecord parse_record(const jl::Value* v) {
  LabClaimRecord r;
  if (!v || !v->is_object()) return r;
  r.empirical = str_or(*v, "empirical");
  r.formal = str_or(*v, "formal");
  r.faithfulness = str_or(*v, "faithfulness");
  r.review = str_or(*v, "review");
  r.lean_declaration = str_or(*v, "lean_declaration");
  r.axioms = string_array(v->find("axioms"));
  r.axioms_source = str_or(*v, "axioms_source");
  r.axiom_extension_reviewed = v->bool_or("axiom_extension_reviewed", false);
  r.reviewed_source = str_or(*v, "reviewed_source");
  if (const auto* ev = v->find("evidence"); ev && ev->is_array()) {
    for (const auto& item : ev->arr_val) {
      if (!item.is_object()) continue;
      LabEvidence e;
      e.kind = str_or(item, "kind");
      e.run = str_or(item, "run");
      r.evidence.push_back(std::move(e));
    }
  }
  return r;
}

LabClaimReport parse_report(const jl::Value& obj) {
  LabClaimReport r;
  r.id = str_or(obj, "id");
  r.title = str_or(obj, "title");
  r.path = str_or(obj, "path");
  r.verdict = parse_lab_verdict(str_or(obj, "verdict"));
  r.record = parse_record(obj.find("record"));
  if (const auto* findings = obj.find("findings"); findings && findings->is_array()) {
    for (const auto& item : findings->arr_val) {
      if (!item.is_object()) continue;
      LabFinding f;
      f.code = str_or(item, "code");
      f.severity = str_or(item, "severity");
      f.message = str_or(item, "message");
      r.findings.push_back(std::move(f));
    }
  }
  return r;
}

LabGoal parse_goal_obj(const jl::Value& obj) {
  LabGoal g;
  g.id = str_or(obj, "id");
  g.title = str_or(obj, "title");
  g.body = str_or(obj, "body");
  g.created_at = str_or(obj, "created_at");
  g.updated_at = str_or(obj, "updated_at");
  g.status = str_or(obj, "status");
  return g;
}

LabProposal parse_proposal_obj(const jl::Value& obj) {
  LabProposal p;
  p.id = str_or(obj, "id");
  p.goal_id = str_or(obj, "goal_id");
  p.title = str_or(obj, "title");
  p.rationale = str_or(obj, "rationale");
  p.learn_next = string_array(obj.find("learn_next"));
  p.related_claims = string_array(obj.find("related_claims"));
  if (const auto* c = obj.find("confidence"); c && c->is_number()) p.confidence = c->double_val;
  p.agent = str_or(obj, "agent");
  p.created_at = str_or(obj, "created_at");
  p.task_id = str_or(obj, "task_id");
  p.source = str_or(obj, "source");
  return p;
}

LabImportedRun parse_run_obj(const jl::Value& obj) {
  LabImportedRun r;
  r.run_id = str_or(obj, "run_id");
  r.kind = str_or(obj, "kind");
  r.problem = str_or(obj, "problem");
  r.graph_id = str_or(obj, "graph_id");
  if (const auto* s = obj.find("seed"); s && s->is_number()) {
    r.seed = static_cast<int64_t>(s->double_val);
  }
  if (const auto* f = obj.find("feasible"); f && f->is_bool()) r.feasible = f->bool_val;
  r.exploration_mode = obj.bool_or("exploration_mode", false);
  r.golden_eligible = obj.bool_or("golden_eligible", true);
  r.manifest_sha256 = str_or(obj, "manifest_sha256");
  r.metrics_sha256 = str_or(obj, "metrics_sha256");
  r.producing_revision = str_or(obj, "producing_revision");
  r.experiment_note = str_or(obj, "experiment_note");
  if (const auto* arts = obj.find("artifacts"); arts && arts->is_array()) {
    r.artifact_count = arts->arr_val.size();
  }
  r.imported_at = str_or(obj, "imported_at");
  return r;
}

}  // namespace

LabVerdict parse_lab_verdict(std::string_view text) {
  if (text == "pass") return LabVerdict::Pass;
  if (text == "warn") return LabVerdict::Warn;
  if (text == "fail") return LabVerdict::Fail;
  return LabVerdict::Unknown;
}

const char* lab_verdict_label(LabVerdict v) {
  switch (v) {
    case LabVerdict::Pass: return "Pass";
    case LabVerdict::Warn: return "Warnings";
    case LabVerdict::Fail: return "Fails the rules";
    case LabVerdict::Unknown: break;
  }
  return "Unknown";
}

const char* lab_verdict_token(LabVerdict v) {
  switch (v) {
    case LabVerdict::Pass: return "ok";
    case LabVerdict::Warn: return "warn";
    case LabVerdict::Fail: return "error";
    case LabVerdict::Unknown: break;
  }
  return "";
}

bool parse_lab_status_json(std::string_view json, LabStatus& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* checks = root.find("checks");
  if (!checks || !checks->is_array()) {
    if (error) *error = "missing checks array";
    return false;
  }
  LabStatus status;
  for (const auto& item : checks->arr_val) {
    if (!item.is_object()) continue;
    LabCheck c;
    c.id = str_or(item, "id");
    c.label = str_or(item, "label");
    c.available = item.bool_or("available", false);
    c.detail = str_or(item, "detail");
    c.needed_for = str_or(item, "needed_for");
    status.checks.push_back(std::move(c));
  }
  out = std::move(status);
  return true;
}

bool parse_lab_claims_json(std::string_view json, std::vector<LabClaimReport>& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* reports = root.find("reports");
  if (!reports || !reports->is_array()) {
    if (error) *error = "missing reports array";
    return false;
  }
  std::vector<LabClaimReport> rows;
  for (const auto& item : reports->arr_val) {
    if (item.is_object()) rows.push_back(parse_report(item));
  }
  out = std::move(rows);
  return true;
}

bool parse_lab_goals_json(std::string_view json, std::vector<LabGoal>& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* goals = root.find("goals");
  if (!goals || !goals->is_array()) {
    if (error) *error = "missing goals array";
    return false;
  }
  std::vector<LabGoal> rows;
  for (const auto& item : goals->arr_val) {
    if (item.is_object()) rows.push_back(parse_goal_obj(item));
  }
  out = std::move(rows);
  return true;
}

bool parse_lab_goal_json(std::string_view json, LabGoal& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* goal = root.find("goal");
  if (!goal || !goal->is_object()) {
    if (error) *error = "missing goal object";
    return false;
  }
  out = parse_goal_obj(*goal);
  return true;
}

bool parse_lab_proposals_json(std::string_view json, std::vector<LabProposal>& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* proposals = root.find("proposals");
  if (!proposals || !proposals->is_array()) {
    if (error) *error = "missing proposals array";
    return false;
  }
  std::vector<LabProposal> rows;
  for (const auto& item : proposals->arr_val) {
    if (item.is_object()) rows.push_back(parse_proposal_obj(item));
  }
  out = std::move(rows);
  return true;
}

bool parse_lab_runs_json(std::string_view json, std::vector<LabImportedRun>& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* runs = root.find("runs");
  if (!runs || !runs->is_array()) {
    if (error) *error = "missing runs array";
    return false;
  }
  std::vector<LabImportedRun> rows;
  for (const auto& item : runs->arr_val) {
    if (item.is_object()) rows.push_back(parse_run_obj(item));
  }
  out = std::move(rows);
  return true;
}

bool parse_lab_run_import_json(std::string_view json, LabImportedRun& out, std::string* error) {
  jl::Value root;
  if (!parse_root_object(json, root, error)) return false;
  const auto* run = root.find("run");
  if (!run || !run->is_object()) {
    if (error) *error = "missing run object";
    return false;
  }
  out = parse_run_obj(*run);
  return true;
}

bool lab_goal_create_body(std::string_view title, std::string_view body, std::string& json_out,
                          std::string* error) {
  if (title.empty()) {
    if (error) *error = "title must not be empty";
    return false;
  }
  json_out = std::string("{\"title\":\"") + json_escape(title) + "\",\"body\":\"" + json_escape(body) +
             "\"}";
  return true;
}

bool lab_evidence_body(std::string_view path, std::string_view kind, std::string_view run,
                       std::string& json_out, std::string* error) {
  if (path.empty() || run.empty()) {
    if (error) *error = "path and run are required";
    return false;
  }
  if (kind != "SUPPORTS" && kind != "REFUTES") {
    if (error) *error = "kind must be SUPPORTS or REFUTES";
    return false;
  }
  json_out = std::string("{\"path\":\"") + json_escape(path) + "\",\"kind\":\"" + json_escape(kind) +
             "\",\"run\":\"" + json_escape(run) + "\"}";
  return true;
}

bool lab_run_import_body(std::string_view path, std::string& json_out, std::string* error) {
  if (path.empty()) {
    if (error) *error = "run archive path must not be empty";
    return false;
  }
  json_out = std::string("{\"path\":\"") + json_escape(path) + "\"}";
  return true;
}

int lab_missing_count(const LabStatus& status) {
  int n = 0;
  for (const auto& c : status.checks)
    if (!c.available) ++n;
  return n;
}

int lab_failing_claims(const std::vector<LabClaimReport>& reports) {
  int n = 0;
  for (const auto& r : reports)
    if (r.verdict == LabVerdict::Fail) ++n;
  return n;
}

}  // namespace rp::dashboard::research
