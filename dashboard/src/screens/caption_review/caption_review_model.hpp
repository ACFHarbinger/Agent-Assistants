#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::caption_review {

struct Group {
  std::vector<std::string> files;
  std::string caption;
  std::optional<bool> approved;
  bool warning = false;
  std::map<std::string, std::string> overrides;
  std::string effective(const std::string& file) const;
};

struct TokenRow {
  std::string label;
  std::string caption;
  int tokens = 0;
  bool over_75 = false;
};

struct TokenAudit {
  int limit = 75;
  std::string method;
  std::vector<TokenRow> rows;
};

struct Review {
  std::string bundle;
  std::string revision;
  std::string brief;
  std::optional<bool> approved;
  std::vector<Group> groups;
  TokenAudit tokens;
};

enum class Filter { All, Pending, Approved, Revision, Flagged };

struct Progress {
  int approved = 0;
  int flagged = 0;
  int total = 0;
};

bool matches(const Group& group, Filter filter);
bool flagged(const Review& review, const Group& group);
Progress progress(const Review& review);
bool operator==(const Review& a, const Review& b);
bool operator==(const Group& a, const Group& b);

// Only replace out after the entire response has been validated.
bool parse_review(const std::string& body, Review& out);
std::string save_body(const Review& review);

// CLIP content-token count. Uses the server audit when the caption is unchanged;
// otherwise the documented offline CLIP pre-token fallback so the editor can
// show a count before a caption grows or is saved.
int clip_token_count(const std::string& text);
bool over_clip_limit(int tokens, int limit = 75);
int caption_tokens(const Review& review, const Group& group, const std::string& caption);
bool group_over_limit(const Review& review, const Group& group);

}  // namespace rp::dashboard::caption_review
