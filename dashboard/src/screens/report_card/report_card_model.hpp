#pragma once

// Qt-free core for the advisory training report card and checkpoint tournament (#553).
// Parses GET /research/bench/report/{run} and the tournament ranking payload.
// Neither payload picks a winner; the overseer does.

#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::report_card {

struct EvidenceChip {
  std::string id;
  std::string label;
  std::string source;
  bool has_step = false;
  int step = 0;
  bool has_value = false;
  double value = 0.0;
};

struct CardAnswer {
  std::string question;
  std::string answer;
  std::string colour;
  std::string threshold;
  std::string source;
  std::string detail;
  std::vector<EvidenceChip> evidence;
};

struct ReportCard {
  std::string name;
  std::string note;
  bool advisory = true;
  bool picks_winner = false;
  std::vector<CardAnswer> answers;
};

struct RankRow {
  std::string item;
  double rating = 0.0;
  double ci_lo = 0.0;
  double ci_hi = 0.0;
};

struct TournamentView {
  std::string note;
  bool advisory = true;
  bool picks_winner = false;
  bool winner_is_null = true;
  std::vector<std::string> order;
  std::vector<RankRow> leaderboard;
  std::string next_left;
  std::string next_right;
};

bool parse_report_card(const json_lite::Value& root, ReportCard& out);
bool parse_report_card_json(const std::string& body, ReportCard& out);
bool parse_tournament(const json_lite::Value& root, TournamentView& out);
bool parse_tournament_json(const std::string& body, TournamentView& out);

// True when every answer that lacks evidence is not green.
bool never_green_without_data(const ReportCard& card);

std::string report_url(const std::string& run);
std::string colour_token(const std::string& colour);

}  // namespace rp::dashboard::report_card
