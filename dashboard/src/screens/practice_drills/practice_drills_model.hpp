#pragma once

// Qt-free core for HITL practice drills (#650): parse drill lists and check
// replies. The attempt text is never replaced with a solver solution.

#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::practice_drills {

struct DrillRow {
  std::string id;
  std::string kind;
  std::string title;
  std::string prompt;
  std::string statement;
  std::string attempt_help;
  std::string last_attempt;
  std::string last_verdict;
};

struct DrillList {
  std::vector<DrillRow> drills;
};

struct CheckResult {
  bool ok = false;
  bool rewritten = false;
  std::string id;
  std::string kind;
  std::string attempt;
  std::string verdict;
  std::string detail;
};

bool parse_drill_list(const json_lite::Value& root, DrillList& out);
bool parse_drill(const json_lite::Value& root, DrillRow& out);
bool parse_check_result(const json_lite::Value& root, CheckResult& out);

// POST body: {"attempt": "<Cross's text>"}. The attempt is copied unchanged.
json_lite::Value build_submit_payload(const std::string& attempt);

}  // namespace rp::dashboard::practice_drills
