#pragma once

#include <string>
#include <vector>

namespace rp::dashboard::provenance_join {

struct JoinLink {
  std::string field;
  std::string value;
  std::string strength;
  std::string source;
  bool as_fact = false;
};

struct JoinView {
  std::string image;
  std::string sha256;
  std::vector<JoinLink> links;
  std::string facts_text;
  std::string guessed_text;
  bool queued = false;
};

struct RerunPreview {
  bool queued = false;
  bool complete = false;
  bool matches_original = false;
  std::string submission_text;
};

bool parse_join_json(const std::string& body, JoinView& out);
bool parse_rerun_json(const std::string& body, RerunPreview& out);
std::string format_link_row(const JoinLink& link);
bool guessed_shown_as_fact(const JoinView& view);

}  // namespace rp::dashboard::provenance_join
