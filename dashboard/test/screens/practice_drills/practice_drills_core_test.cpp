// Qt-free ctest for the practice drills screen core (#650).

#include <cstdlib>
#include <iostream>
#include <string>

#include "core/json/json_lite.hpp"
#include "screens/practice_drills/practice_drills_model.hpp"

using namespace rp::dashboard::practice_drills;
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
  const std::string body = R"({
    "drills": [
      {"id": "lean-zero-add", "kind": "lean", "title": "Lean", "prompt": "Prove it.",
       "statement": "theorem zero_add_drill (n : Nat) : 0 + n = n",
       "attempt_help": "Write a proof."},
      {"id": "optim-two-var", "kind": "optim", "title": "LP", "prompt": "Write the model."},
      {"id": "routing-a-to-e", "kind": "routing", "title": "Path", "prompt": "Write a walk."}
    ]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse list");
  DrillList list;
  expect(parse_drill_list(root, list), "parse drills");
  expect(list.drills.size() == 3, "three drills");
  expect(list.drills[0].kind == "lean" && list.drills[1].kind == "optim" &&
             list.drills[2].kind == "routing",
         "one of each kind");
  expect(list.drills[0].prompt.find("Nat.zero_add") == std::string::npos, "no solution in prompt");

  const std::string check_body = R"({
    "ok": false, "rewritten": false, "id": "routing-a-to-e", "kind": "routing",
    "attempt": "A B D E", "verdict": "rejected", "detail": "walk is feasible but not shortest"
  })";
  Value check_root;
  expect(rp::dashboard::json_lite::parse(check_body, check_root), "parse check");
  CheckResult result;
  expect(parse_check_result(check_root, result), "parse result");
  expect(!result.ok && !result.rewritten, "rejected without rewrite");
  expect(result.attempt == "A B D E", "wrong attempt kept");

  const auto payload = build_submit_payload("A B D E");
  expect(payload.string_or("attempt") == "A B D E", "payload keeps attempt");
  expect(!parse_drill_list(Value::array(), list), "reject non-object");
  std::cout << "practice_drills_core_test OK\n";
  return 0;
}
