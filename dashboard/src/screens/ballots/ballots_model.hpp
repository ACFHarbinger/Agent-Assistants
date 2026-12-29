#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::ballots {

struct BallotFamilySummary {
  std::string kind;
  std::string label;
  std::string issue;
  int ballots = 0;
  int total_items = 0;
  int voted_items = 0;
};

struct BallotSummary {
  std::string slug;
  std::string kind;
  std::string kind_label;
  std::string arm;
  std::string title;
  std::string issue;
  int total = 0;
  int voted = 0;
  int remaining = 0;
  std::string status;
};

struct BallotVote {
  std::string ts;
  std::string item_id;
  std::string choice;
  std::string reviewer;
  std::string note;
  std::map<std::string, std::string> recall;
  std::optional<bool> include_in_draft;
};

struct BallotItem {
  std::string item_id;
  std::string label;
  bool has_image_a = false;
  bool has_image_b = false;
  // Optional family-specific fields
  std::string target_prop;
  std::string target_colour;
  std::string stratum;
  std::string split;
  std::string sheet;
  std::string view;
  std::string lock_sha256;
  std::string view_sha256;
  std::string tag;
  std::string field;
  std::string slot;
  double score = 0.0;
  bool checked = false;
  std::optional<BallotVote> vote;
};

struct BallotDetail {
  std::string slug;
  std::string kind;
  std::string kind_label;
  std::string arm;
  std::string sheet_id;
  std::string title;
  std::string issue;
  int total = 0;
  int voted = 0;
  int remaining = 0;
  std::string status;
  std::vector<BallotItem> items;
};

struct BallotListState {
  std::vector<BallotSummary> ballots;
  std::vector<BallotFamilySummary> families;
  int total_ballots = 0;
};

struct ChoiceOption {
  std::string value;
  std::string label;
  std::string key_hint;
};

BallotListState parse_ballot_list(const std::string& json_text);
BallotDetail parse_ballot_detail(const std::string& json_text);

std::vector<BallotSummary> filter_ballots(const std::vector<BallotSummary>& items,
                                          const std::string& family_kind,
                                          const std::string& query);

int next_unvoted_index(const BallotDetail& detail, int start_index);

std::vector<ChoiceOption> choice_options_for_kind(const std::string& kind);

std::string build_vote_payload(const BallotDetail& detail, const BallotItem& item,
                               const std::string& choice, const std::string& reviewer,
                               const std::string& note,
                               const std::map<std::string, std::string>& recall = {},
                               std::optional<bool> include_in_draft = std::nullopt);

}  // namespace rp::dashboard::ballots
