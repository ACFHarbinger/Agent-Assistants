// Qt-free ctest for HITL-DASH hints, not solutions (#657).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/hints/hints_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::hints;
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
  const std::string hidden = R"({
    "notice": "Hints, not solutions.",
    "patched": false,
    "rewritten": false,
    "items": [{"id": "issue-657", "title": "Hints", "marked_by": "cross",
               "attempt": "Cross wrote this.\nfailing check: red\n",
               "status": "submitted", "hint_requested": false,
               "review_requested": false, "hint_hidden": true}]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(hidden, root), "parse hidden body");
  Store store;
  expect(parse_store(root, store), "parse hidden store");
  expect(store.items.size() == 1 && store.items[0].id == "issue-657", "item");
  expect(store.items[0].hint_hidden, "hint stays hidden");
  expect(store.items[0].hint.empty(), "hidden store has no hint text");
  expect(!store.patched, "store is not patched");

  const std::string revealed = R"({
    "notice": "Hints, not solutions.",
    "patched": false,
    "items": [{"id": "issue-657", "title": "Hints", "marked_by": "cross",
               "attempt": "Cross wrote this.", "status": "submitted",
               "hint_requested": true, "hint_hidden": false,
               "hint": "A failing check is named. Read that check before changing anything else.",
               "review_requested": true,
               "review": {"summary": "Review of Cross's attempt. No patch is included.",
                          "patched": false, "contains_patch": false,
                          "findings": [{"kind": "failing_check",
                                        "detail": "The attempt names a failing check."}]}}]
  })";
  expect(rp::dashboard::json_lite::parse(revealed, root), "parse revealed body");
  expect(parse_store(root, store), "parse revealed store");
  expect(store.items[0].hint_requested, "hint requested");
  expect(!store.items[0].hint.empty(), "hint text present after request");
  expect(!contains_patch(store.items[0].hint), "hint is not a patch");
  expect(store.items[0].review.findings.size() == 1, "review finding");
  expect(!contains_patch(store.items[0].review.summary), "review summary is not a patch");
  expect(!contains_patch(store.items[0].review.findings[0].detail), "finding is not a patch");
  expect(contains_patch("diff --git a/x b/x\n--- a/x\n+++ b/x\n@@ -1 +1 @@\n"),
         "detector sees a unified diff");

  const auto mark = build_mark_payload("issue-657", "Hints");
  expect(mark.string_or("id") == "issue-657", "mark payload");
  const auto attempt = build_attempt_payload("issue-657", "typed diff");
  expect(attempt.string_or("attempt") == "typed diff", "attempt payload is the typed text");
  expect(!parse_store(Value::array(), store), "reject non-object");
  std::cout << "hints_core_test OK\n";
  return 0;
}
