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

struct Review {
  std::string bundle;
  std::string revision;
  std::string brief;
  std::optional<bool> approved;
  std::vector<Group> groups;
};

enum class Filter { All, Pending, Approved, Revision, Flagged };

struct Progress {
  int approved = 0;
  int flagged = 0;
  int total = 0;
};

bool matches(const Group& group, Filter filter);
Progress progress(const Review& review);
bool operator==(const Review& a, const Review& b);
bool operator==(const Group& a, const Group& b);

// Only replace out after the entire response has been validated.
bool parse_review(const std::string& body, Review& out);
std::string save_body(const Review& review);

}  // namespace rp::dashboard::caption_review
