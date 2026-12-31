#include "screens/provenance_join/provenance_join_model.hpp"

#include <iostream>

using namespace rp::dashboard::provenance_join;

int main() {
  int failures = 0;
  auto check = [&](bool passed, const char* message) {
    if (!passed) {
      std::cerr << message << '\n';
      ++failures;
    }
  };

  const std::string body = R"({
    "image":"sample_seed_47.png",
    "sha256":"abc",
    "queued":false,
    "links":[
      {"field":"seed","value":11,"strength":"recorded","source":"png-metadata","as_fact":true},
      {"field":"seed","value":47,"strength":"guessed","source":"filename","as_fact":true}
    ],
    "facts":{"seed":{"value":11,"strength":"recorded","as_fact":true},"sampler":{"unknown":true,"reason":"unrecorded"}},
    "guessed":[{"field":"seed","value":47,"strength":"guessed","as_fact":false}]
  })";
  JoinView view;
  check(parse_join_json(body, view), "parse join");
  check(view.links.size() == 2, "two links");
  check(view.links[1].strength == "guessed" && !view.links[1].as_fact, "guessed is not fact");
  check(!guessed_shown_as_fact(view), "guessed never shown as fact");
  check(view.facts_text.find("seed: 11 (recorded)") != std::string::npos, "fact seed recorded");
  check(view.facts_text.find("sampler: unknown") != std::string::npos, "missing stays unknown");
  check(view.guessed_text.find("guessed seed=47") != std::string::npos, "guess listed apart");

  RerunPreview preview;
  check(parse_rerun_json(
            R"({"queued":true,"complete":true,"matches_original":true,"submission":{"seed":11}})",
            preview),
        "parse rerun");
  check(!preview.queued, "preview never queues");
  check(preview.matches_original, "complete preview matches original");
  return failures == 0 ? 0 : 1;
}
