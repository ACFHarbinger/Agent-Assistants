#include "screens/deduplicator/model.hpp"

#include <iostream>

using namespace rp::dashboard;
using namespace rp::dashboard::deduplicator;
using json_lite::Value;

static Value image(std::string path) {
  return Value::object({{"path", Value::string(path)}, {"sha256", Value::string(std::string(64, 'a'))},
                        {"reason", Value::string("Exact duplicate")}, {"width", Value::integer(80)},
                        {"height", Value::integer(60)}, {"edited", Value::boolean(false)}});
}

int main() {
  int failed = 0;
  auto check = [&](bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; ++failed; }
  };
  const auto group = Value::object({
      {"keep", image("/in/original.png")}, {"extra", Value::string("preserved")},
      {"duplicates", Value::array({image("/in/duplicate.png"), image("/in/locked/a.png"),
                                   image("/in/b-LOCKED.png"), image("/in/unlocked.png")})}});
  const auto groups = Value::array({group});
  const auto report = Value::object({{"summary", Value::string("4 copies")},
                                     {"groups", groups}, {"moved", Value::array()}});
  const auto text = json_lite::dump(report);
  auto review = Review::parse(text);
  if (!review) return 1;
  check(!Review::parse("{}") && !Review::parse("invalid"), "reject malformed output");
  auto bad = text;
  bad.replace(bad.find("duplicate.png"), 13, "original.png");
  check(!Review::parse(bad), "keeper must never appear among copies");
  check(review->pairs().size() == 4 && review->payload().empty(), "read-only default");
  check(!review->choose(1, true) && !review->choose(2, true) && !review->choose(99, true),
        "ignore locked and invalid choices");
  check(review->choose(0, true) && review->choose(0, true) && review->count() == 1, "idempotent");
  check(review->choose(3, true) && review->choose(0, false), "toggle");
  Value payload;
  if (!json_lite::parse(review->payload(), payload)) return 1;
  check(json_lite::dump(*payload.find("groups")) == json_lite::dump(groups), "send full review");
  check(json_lite::dump(*payload.find("selected")) == R"(["/in/unlocked.png"])", "explicit copies only");
  const auto error = process_error("Dedup failed: Review differs from current scan. Scan again.", true);
  check(error.find("changed since review") != error.npos, "refused stale review");
  return failed;
}
