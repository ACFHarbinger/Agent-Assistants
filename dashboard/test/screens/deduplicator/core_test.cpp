#include "screens/deduplicator/model.hpp"

#include <iostream>

using namespace rp::dashboard;
using namespace rp::dashboard::deduplicator;
using json_lite::Value;

static Value image(std::string path, std::string hash = std::string(64, 'a'),
                   std::string reason = "Exact duplicate") {
  return Value::object({{"path", Value::string(path)}, {"sha256", Value::string(std::move(hash))},
                        {"reason", Value::string(std::move(reason))}, {"width", Value::integer(80)},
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
  check(review->pairs().size() == 2 && review->payload().empty(), "locked masters stay off the copy list");
  check(review->hints().empty(), "exact copies are not hints");
  check(!review->choose(2, true) && !review->choose(99, true), "ignore invalid choices");
  check(review->choose(0, true) && review->choose(0, true) && review->count() == 1, "idempotent");
  check(review->choose(1, true) && review->choose(0, false), "toggle");
  Value payload;
  if (!json_lite::parse(review->payload(), payload)) return 1;
  check(json_lite::dump(*payload.find("groups")) == json_lite::dump(groups), "send full review");
  check(json_lite::dump(*payload.find("selected")) == R"(["/in/unlocked.png"])", "explicit copies only");

  const auto near = Value::object({
      {"keep", image("/in/keep.png", std::string(64, 'a'), "Near-duplicates, original uncertain")},
      {"duplicates", Value::array({image("/in/near.png", std::string(64, 'b'),
                                       "Near-duplicate, lower resolution")})}});
  const auto near_report = Value::object({{"summary", Value::string("1 near")},
                                          {"groups", Value::array({near})},
                                          {"moved", Value::array()}});
  auto near_review = Review::parse(json_lite::dump(near_report));
  if (!near_review) return 1;
  check(near_review->pairs().empty(), "near matches are not proposed copies");
  check(near_review->hints().size() == 1, "near matches become hints");
  check(near_review->distances_missing(), "group near matches have no distances on the current report");
  check(!near_review->choose(0, true) && near_review->payload().empty(), "hints are never merged");

  const auto hinted = Value::object({
      {"summary", Value::string("0 duplicate groups, 1 possible copy")},
      {"groups", Value::array()},
      {"moved", Value::array()},
      {"hints", Value::array({Value::object({
                    {"a", Value::string("/in/keep.png")},
                    {"b", Value::string("/in/near.png")},
                    {"sha256_a", Value::string(std::string(64, 'a'))},
                    {"sha256_b", Value::string(std::string(64, 'b'))},
                    {"dhash_bits", Value::integer(3)},
                    {"phash_bits", Value::integer(2)},
                    {"color_distance", Value::integer(4)},
                    {"note", Value::string("possible copy, not merged")},
                })})}});
  auto hinted_review = Review::parse(json_lite::dump(hinted));
  if (!hinted_review) return 1;
  check(hinted_review->pairs().empty() && hinted_review->hints().size() == 1, "read crawl hints");
  check(hinted_review->hints()[0].dhash_bits == 3 && hinted_review->hints()[0].phash_bits == 2 &&
            hinted_review->hints()[0].color_distance == 4,
        "keep hint distances");
  check(!hinted_review->distances_missing(), "hint distances present");
  check(hinted_review->payload().empty(), "hint list cannot be selected");

  const auto error = process_error("Dedup failed: Review differs from current scan. Scan again.", true);
  check(error.find("changed since review") != error.npos, "refused stale review");
  return failed;
}
