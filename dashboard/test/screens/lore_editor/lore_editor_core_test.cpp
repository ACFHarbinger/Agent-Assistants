// Qt-free ctest for the hand-written lore editor core (#649).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/lore_editor/lore_editor_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::lore_editor;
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
    "notice": "Hand-written atlas only.",
    "rewritten": false,
    "entries": [{"id": "harbour", "title": "Harbour",
                 "body": "Cross typed this.\nclaim: harbour.region = north",
                 "written_by": "cross"}],
    "links": [{"from_id": "harbour", "to_id": "quay", "relation": "allied_with",
               "note": "typed", "written_by": "cross"}],
    "flags": [{"kind": "claim_mismatch", "subject": "harbour",
               "predicate": "region", "detail": "north vs south"}]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse body");
  Store store;
  expect(parse_store(root, store), "parse store");
  expect(store.entries.size() == 1 && store.entries[0].id == "harbour", "entry");
  expect(store.entries[0].body.find("claim: harbour.region = north") != std::string::npos,
         "typed body kept");
  expect(store.links.size() == 1 && store.links[0].relation == "allied_with", "link");
  expect(store.flags.size() == 1 && store.flags[0].kind == "claim_mismatch", "flag");
  expect(!store.rewritten, "check does not rewrite");

  const auto entry = build_entry_payload("harbour", "Harbour", "typed body");
  expect(entry.string_or("id") == "harbour" && entry.string_or("body") == "typed body",
         "entry payload is the typed text");
  const auto link = build_link_payload("harbour", "quay", "allied_with", "typed");
  expect(link.string_or("from_id") == "harbour" && link.string_or("to_id") == "quay",
         "link payload");
  expect(!parse_store(Value::array(), store), "reject non-object");
  std::cout << "lore_editor_core_test OK\n";
  return 0;
}
