#pragma once

// Qt-free core for the native Blind A/B screen (#230), ported from
// dashboard/src/screens/Blind.tsx: pack list, pack info, review draft,
// reveal data, and the POST review payload.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::blind {

enum class Choice { Left, Right, Neither, CannotTell };

extern const std::vector<Choice> kChoices;
Choice parse_choice(const std::string& s);
std::string choice_label(Choice c);   // "Left" / "Right" / "Neither" / "Cannot tell"
std::string choice_value(Choice c);   // "left" / "right" / "neither" / "cannot_tell"

struct ReviewerInfo {
  std::string name;
  bool submitted = false;
};

struct PackInfo {
  std::string pack;
  std::vector<std::string> pairs;
  std::vector<ReviewerInfo> reviewers;
  bool revealed = false;
  std::vector<std::string> choices;
};

struct Pick {
  Choice choice = Choice::CannotTell;
  std::string note;
  std::map<std::string, Choice> criteria;  // empty-string criteria dropped on save
  std::string sha256{};  // public pair PNG, as shown
  bool wrong_for_character = false;
};

struct ReviewDraft {
  bool exists = false;
  bool submitted = false;
  std::vector<std::string> criteria;
  std::map<std::string, Pick> picks;
};

struct RevealPair {
  std::string pair;
  std::string left_is;
  std::string variant;
  std::string seed;
};

struct Reveal {
  std::vector<RevealPair> pairs;
  // counts[choice][pair] = n
  std::map<std::string, std::map<std::string, int64_t>> counts;
  std::vector<std::string> reviewers;
  std::string csv;
  std::string note;
};

bool parse_pack_list(const json_lite::Value& root, std::vector<std::string>& packs_out);
bool parse_pack_info(const json_lite::Value& root, PackInfo& out);
bool parse_review(const json_lite::Value& root, ReviewDraft& out);
bool parse_reveal(const json_lite::Value& root, Reveal& out);

// Post-reveal pooled routes: GET /research/bench/blind/{leaderboard,verdicts,next-pair}.
// Item names stay out of the formatted view until the pack is revealed.
struct LeaderboardRow {
  std::string item;
  double rating = 0.0;
  double ci_lo = 0.0;
  double ci_hi = 0.0;
  int64_t wins = 0;
  int64_t losses = 0;
  bool estimable = false;
};

struct Leaderboard {
  std::string pack;
  bool revealed = false;
  bool connected = false;
  bool mle_exists = false;
  int64_t n_outcomes = 0;
  int64_t ties = 0;
  int64_t pairs = 0;
  std::vector<std::string> reviewers;
  std::vector<LeaderboardRow> rows;
};

struct VerdictSummary {
  int64_t files = 0;
  int64_t lines = 0;
  int64_t keep = 0;
  int64_t maybe = 0;
  int64_t reject = 0;
  int64_t scored = 0;
  std::optional<double> mean_score;
};

struct NextPair {
  std::string pack;
  std::string left;
  std::string right;
  double gain = 0.0;
  std::string reason;
  bool has_pair = false;
};

bool parse_leaderboard(const json_lite::Value& root, Leaderboard& out);
bool parse_verdict_summary(const json_lite::Value& root, VerdictSummary& out);
bool parse_next_pair(const json_lite::Value& root, NextPair& out);

// Read-only text for the Blind pooled-results panel. Before reveal this is a
// hidden-state line and never names an item. After reveal it prints the parsed
// fixture values, including empty leaderboard, verdict and next-pair states.
std::string format_pooled_results(bool revealed, const Leaderboard* board,
                                  const VerdictSummary* verdicts, const NextPair* next);

// POST /blind/{pack}/review body; empty-string criteria are dropped per pick.
json_lite::Value build_review_payload(const std::string& reviewer,
                                      const std::vector<std::string>& criteria,
                                      const std::map<std::string, Pick>& picks,
                                      bool submit);

// URL-encodes a query component (reviewer name).
std::string url_encode(const std::string& raw);

}  // namespace rp::dashboard::blind
