#include "screens/caption_review/caption_review_model.hpp"

#include <iostream>

using namespace rp::dashboard::caption_review;

int main() {
  int failures = 0;
  auto check = [&](bool passed, const char* message) {
    if (!passed) {
      std::cerr << message << '\n';
      ++failures;
    }
  };

  const std::string source = R"({
    "bundle":"test","revision":"r1","brief":"ink\nstudy","approved":false,
    "groups":[
      {"files":["a.png","b.png"],"caption":"paper","warning":true,"approved":null},
      {"files":["c.png"],"caption":"cloth","warning":true,"approved":true},
      {"files":["d.png"],"caption":"wool","warning":false,"approved":false}
    ],"sha256":{"a.png":"server only"}})";
  Review review;
  if (!parse_review(source, review)) return 1;
  check(!review.approved.value_or(true), "revision is distinct from pending");
  const auto status = progress(review);
  check(status.approved == 1 && status.total == 3 && status.flagged == 2, "independent counts");
  auto& group = review.groups.front();
  check(matches(group, Filter::All) && matches(group, Filter::Pending) &&
            !matches(group, Filter::Revision) && !matches(group, Filter::Approved),
        "pending group filters");
  check(matches(review.groups[1], Filter::Approved) && matches(review.groups[1], Filter::Flagged),
        "approved groups may still need attention");
  check(matches(review.groups[2], Filter::Revision) && !matches(review.groups[2], Filter::Flagged),
        "needs revision");
  const auto original = review;
  group.overrides["b.png"] = "bright \"blue\" •";
  check(group.effective("a.png") == "paper" && group.effective("b.png") == "bright \"blue\" •",
        "member edits take precedence only for that member");
  check(!(original == review), "an override counts as a change");
  Review saved;
  const auto request = save_body(review);
  check(request.find("sha256") == std::string::npos, "client never rewrites provenance");
  check(parse_review(request, saved) && saved == review, "save round trip");
  group.overrides.clear();
  check(review == original, "removing an override restores inheritance");
  check(clip_token_count("study, round shape") == 4, "CLIP pre-token fallback counts caption pieces");
  check(clip_token_count("charlotte_rp, 1girl, solo") == 8, "underscores split as CLIP pre-tokens");
  std::string long_caption;
  for (int i = 0; i < 80; ++i) long_caption += "tag ";
  check(over_clip_limit(clip_token_count(long_caption)), "captions over 75 tokens are flagged");
  Review counted;
  const std::string audited = R"({
    "bundle":"test","revision":"r1","brief":"ink","approved":null,
    "groups":[{"files":["a.png"],"caption":"paper","warning":false,"approved":null}],
    "token_audit":{"limit":75,"method":"clip-bpe","rows":[
      {"label":"Group 1","caption":"paper","tokens":1,"over_75":false}
    ],"over_75":[]}})";
  check(parse_review(audited, counted) && counted.tokens.rows.size() == 1 &&
            counted.tokens.rows.front().tokens == 1,
        "server token audit is kept for the loaded caption");
  counted.groups.front().caption = long_caption;
  check(group_over_limit(counted, counted.groups.front()) && flagged(counted, counted.groups.front()),
        "a grown caption is counted and flagged before save");
  auto reject = [&](std::string invalid) {
    check(!parse_review(invalid, review) && review == original, "invalid loads preserve the editor");
  };
  reject("{}");
  reject(std::string(source).replace(source.find("null"), 4, "0"));
  reject(std::string(source).replace(source.find("c.png"), 5, "a.png"));
  reject(std::string(request).replace(request.rfind("b.png"), 5, "c.png"));
  return failures ? 1 : 0;
}
